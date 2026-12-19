"""Bounded native workers for outcome training. No model writes from the game."""
import concurrent.futures
import hashlib
import json
import os
from pathlib import Path
import queue
import struct
import subprocess
import threading

import numpy as np

from layout import BASE, EXTRAS, MAGIC, ROLES, VERSION, digest


def sha(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def identities(folder):
    return {str(role):str(struct.unpack_from("<Q",(folder / f"role-{role}.field").read_bytes(),24)[0])
            for role in ROLES}


def deployment(row):
    # Entities::spawn uses (process-local world epoch << 32) | spawn serial.
    # Sequential native jobs get different epochs. Preserve the serial,
    # require a single epoch per world and keep every physical field.
    epochs, serials = set(),set()
    def spawn(obj):
        if not obj:
            return obj
        ref = obj["ref"]
        epoch, serial = divmod(ref,1<<32)
        if (type(ref) is not int or not 0<epoch<0x7fffffff or not serial or
                serial in serials or (epochs and epoch not in epochs)):
            raise RuntimeError("Invalid or mixed native actor identity")
        serials.add(serial)
        epochs.add(epoch)
        return {**obj,"ref":serial}
    start=row.get("start")
    actors=[spawn(x) for x in start] if isinstance(start,list) else spawn(start)
    return [row.get("experiment"),row.get("role"),row.get("seed"),actors,
            *(spawn(row.get(k)) for k in ("target_start","second_start","ally_start","patient_start")),
            row.get("pvp_stealth")]


def paired_digest(rows):
    starts=[deployment(row) for row in rows]
    if any(not start[3] for start in starts):
        raise RuntimeError("Missing native deployment")
    data=json.dumps(starts,allow_nan=False,sort_keys=True,separators=(",",":")).encode()
    return hashlib.sha256(data).hexdigest()


def baseline(folder):
    result = {}
    for role in ROLES:
        raw = (folder / f"role-{role}.field").read_bytes()
        magic, version, index, seed, size, tag = struct.unpack_from("<8sIIIIQ", raw)
        if (magic,version,index,size) != (MAGIC,VERSION,role,BASE+EXTRAS) or len(raw)!=32+4*size:
            raise ValueError(f"This trainer needs the v{VERSION} residual layout")
        if digest(raw[32:]) != tag:
            raise ValueError(f"Bad payload tag for role {role}")
        values = np.frombuffer(raw, "<f4", size, 32)
        if not np.isfinite(values).all() or abs(values).max() > 64:
            raise ValueError(f"Invalid trained coefficient for role {role}")
        result[role] = np.frombuffer(raw, "<f4", EXTRAS, 32+BASE*4)
    return result


def case_batch(cases, patches, threads):
    expanded=[]
    if not cases or not 1<=threads<=4:
        raise ValueError("Invalid case batch")
    role=cases[0][1]
    for task,which,seed,count,*offset in cases:
        start,=offset or [0]
        eligible=task.split("-")[0] in ("duel","cross","squad","contest") or (
            role in (1,3) and task.startswith("marks-"))
        if (role!=which or not eligible or
                "-film" in task or not 0<=seed<seed+count<=1000000000 or len(expanded)+count>256):
            raise ValueError("Invalid case or excessive batch")
        expanded.extend(dict(task=task,seed=int(seed+j),index=int(start+j)) for j in range(count))
    return dict(task="batch",role=role,seed=0,count=len(expanded),patches=patches,threads=threads,cases=expanded)


def case_groups(cases, limit=48):
    """Keep a STOP_NEW_JOBS boundary even in large finalist panels."""
    if not 1<=limit<=256:
        raise ValueError("Invalid batch size")
    stack=[]
    room=limit
    for task,role,seed,count in cases:
        if count<1 or count>=1000:
            raise ValueError("Invalid case count")
        index=0
        while count:
            part=min(count,room)
            stack.append((task,role,seed,part,index))
            count-=part
            seed+=part
            index+=part
            room-=part
            if not room:
                yield stack
                stack=[]
                room=limit
    if stack:
        yield stack


class Simulator:
    """Keep a fixed number of native workers. Each receives one job at a time."""
    def __init__(self, opt):
        self.opt = opt
        self.workers = []
        self.source=identities(opt.source)
        self.opponents=identities(opt.opponent or opt.source)
        self.idle = queue.SimpleQueue()
        self.stop = opt.evidence.parent / "STOP_NEW_JOBS"
        self.pool = concurrent.futures.ThreadPoolExecutor(max_workers=opt.workers)
        self.case_threads = getattr(opt,"case_threads",1)
        self.failed = threading.Event()
        if not 1<=self.case_threads<=4 or (self.case_threads>1 and opt.workers!=1):
            raise ValueError("Parallel case batches use a single experiment process")

    def __enter__(self):
        if self.stop.exists() or not 1 <= self.opt.workers <= 2:
            raise RuntimeError("No training slots requested or stop file present")
        if os.name == "nt":
            cmd = "(Get-Process -Name 'curved*','field_*' -ErrorAction SilentlyContinue | Measure-Object).Count"
            active = int(subprocess.check_output(["powershell.exe","-NoProfile","-Command",cmd], text=True,
                                                 creationflags=subprocess.CREATE_NO_WINDOW).strip())
            if active + self.opt.workers > 2:
                raise RuntimeError(f"Busy machine ({active} other native processes)")
        try:
            for worker in range(self.opt.workers):
                with (self.opt.evidence / f"sim-{worker}.err").open("x") as log:
                    command=[self.opt.exe.resolve(),Path.cwd(),self.opt.source.resolve(),"evaluate","all","0","1","0"]
                    if self.opt.opponent:
                        command.append(self.opt.opponent.resolve())
                    proc = subprocess.Popen(command, stdin=subprocess.PIPE,
                                            stdout=subprocess.PIPE,stderr=log,text=True,encoding="utf-8",
                                            creationflags=getattr(subprocess,"CREATE_NO_WINDOW",0))
                self.workers.append(proc)
                self.idle.put(proc)
            return self
        except BaseException:
            self.__exit__(True,None,None)
            raise

    def __exit__(self, err, *_):
        self.pool.shutdown(wait=True,cancel_futures=True)
        bad = []
        for worker in self.workers:
            try:
                worker.stdin.close()
            except BrokenPipeError:
                pass
            if worker.wait():
                bad.append(worker.returncode)
            worker.stdout.close()
        if bad and not err:
            raise RuntimeError(f"Native worker errors {bad}")

    def execute(self, job):
        proc = self.idle.get()
        pending=False
        try:
            if self.failed.is_set() or self.stop.exists():
                raise InterruptedError("STOP_NEW_JOBS")
            pending=True
            proc.stdin.write(json.dumps(job,allow_nan=False,separators=(",",":"))+"\n")
            proc.stdin.flush()
            result = []
            for index in range(job["count"]):
                case=job["cases"][index] if "cases" in job else dict(task=job["task"],seed=job["seed"]+index)
                line = proc.stdout.readline()
                if not line:
                    raise RuntimeError("Native worker closed early, see sim-*.err")
                row = json.loads(line)
                if "-spar" in case["task"] and row["opponent"]["banks"]!=self.opponents:
                    raise RuntimeError("Wrong training opponent")
                if (row["experiment"] != case["task"] or row["role"] != job["role"] or
                        row["seed"] != case["seed"] or row["seed"] >= 1 << 30 or row["missed"] or
                        row["updates"] or not row["continuity"] or row.get("teacher") or
                        row["information"]["unbound"] or row.get("opponent",{}).get("missed")):
                    raise RuntimeError("Unqualified training trajectory")
                result.append(row)
            return result
        except BaseException:
            # A rejected line can leave enough unread replies to fill a
            # pipe. Never send another candidate to a desynchronized worker.
            self.failed.set()
            if pending and proc.poll() is None:
                proc.terminate()
            raise
        finally:
            self.idle.put(proc)

    def run(self, cases, proposals):
        # The incumbent, mean and baseline can be identical. Share a run
        # only within one batch with the very same worlds, roles, opponents
        # and complete coefficient patches. No cache persists between calls.
        unique, positions, mapping = [], {}, []
        for proposal in proposals:
            key = json.dumps(proposal, allow_nan=False, separators=(",", ":"), sort_keys=True)
            if key not in positions:
                positions[key] = len(unique)
                unique.append(proposal)
            mapping.append(positions[key])
        if self.case_threads>1:
            grouped=list(case_groups(cases))
            jobs=[case_batch(batch,p,self.case_threads) for p in unique for batch in grouped]
            stride=len(grouped)
        else:
            jobs = [dict(task=task, role=role, seed=int(seed), count=int(count), patches=p)
                    for p in unique for task,role,seed,count in cases]
            stride=len(cases)
        rows = list(self.pool.map(self.execute, jobs))
        self.executed = sum(len(batch) for batch in rows)
        results = [[r for batch in rows[i:i+stride] for r in batch] for i in range(0,len(rows),stride)]
        self.starts=paired_digest(results[0])
        for p,run in zip(unique,results,strict=True):
            if paired_digest(run)!=self.starts:
                raise RuntimeError("Candidate comparison changed the physical deployment")
            roster=self.source.copy()
            for patch in p:
                roster.pop(str(patch["role"]))
            for row in run:
                active=row.get("banks",{str(row["role"]):row["bank"]})
                if active[str(row["role"])]!=row["bank"]:
                    raise RuntimeError("Unmatched primary role")
                for key,tag in active.items():
                    if roster.setdefault(key,tag)!=tag:
                        raise RuntimeError("A candidate changed banks across its episodes")
        return [results[i] for i in mapping]
