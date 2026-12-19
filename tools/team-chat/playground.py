"""Window for trying saved team-chat checkpoints against short conversations."""

import argparse
from copy import deepcopy
from concurrent.futures import ThreadPoolExecutor
import json
from pathlib import Path
import time
import tkinter as tk
from tkinter import filedialog, ttk

from chat import DEFAULT_BASE, HERE, OUTPUT, compatible, offline_environment
from data import Catalog, MAX_HISTORY, MAX_REPORTS, VERSION, validate_row


MAP_NAMES = {"coppermere": "Coppermere", "rimegate": "Rimegate Valley", "timberline": "Timberline Gulch"}
KIND_NAMES = {
    "report.incoming": "Incoming enemies", "report.threat": "Threat reported", "report.clear": "Area reported clear",
    "request.support": "Support requested", "request.cover": "Cover requested", "request.follow": "Follow requested",
    "plan.rotate": "Objective change proposed", "commitment.move": "Movement announced",
    "report.patch": "Report corrected", "report.retract": "Report withdrawn",
    "inconclusive": "Inconclusive", "no_action": "Ordinary chat",
}
STARTERS = {
    "Correction": ("coppermere", "inc LM 5", "I mean GM",
                   {"site": "lumber_mill", "count": {"min": 5, "max": 5}}),
    "Cancellation": ("coppermere", "inc LM 5", "nvm",
                     {"site": "lumber_mill", "count": {"min": 5, "max": 5}}),
    "Follow a bot": ("coppermere", "Heading from Farm to BS", "follow her", None),
    "Need support": ("coppermere", None, "need help at LM", None),
    "Change objective": ("coppermere", None, "let's get farm instead of st", None),
    "Ordinary chat": ("coppermere", None, "farm looks great with the new grass", None),
}


def saved_checkpoints():
    folders = [OUTPUT / "million-run-01", OUTPUT / "million-run-02"]
    paths = sorted(
        (path for folder in folders for path in folder.glob("epoch-*.pt")),
        key=lambda path: (path.name, path.parent.name), reverse=True,
    )
    return dict([("Seed checkpoint", OUTPUT / "seed-v2-model" / "best.pt"),
                 *((f"Million-example epoch {int(path.stem.split('-')[-1])}", path) for path in paths)])


def snapshot(map_id, messages, reports, cues, speaker, text, sequence):
    now = time.monotonic()

    def age(item):
        result = item.copy()
        result["age_ms"] = max(0, int((now - result.pop("_time")) * 1000))
        return result

    return {
        "schema_version": VERSION, "id": f"play.{sequence}", "group": "playground", "map": map_id,
        "message": {"id": f"m{sequence}", "speaker": speaker, "text": text, "source": "player"},
        "history": [age(item) for item in messages[-MAX_HISTORY:]],
        "reports": [age(item) for item in reports],
        "cues": deepcopy(cues),
    }


def apply_preview(row, result, reports, observed_at):
    """Keep reports for the next local example only."""
    for index, clause in enumerate(result["clauses"]):
        proposal = clause.get("proposal")
        if proposal is None:
            continue
        kind = proposal["kind"]
        if kind in ("report.incoming", "report.threat"):
            report = {"id": f"{row['message']['id']}.{index}", "owner": row["message"]["speaker"], "revision": 1,
                      "site": proposal["site"], "message_id": row["message"]["id"], "_time": observed_at}
            if "count" in proposal:
                report["count"] = proposal["count"]
            reports.append(report)
            del reports[:-MAX_REPORTS]
        if kind in ("report.patch", "report.retract"):
            target = proposal["report"]
            report = next((item for item in reports if item["id"] == target["report_id"] and
                           item["revision"] == target["expected_revision"]), None)
            if report is None or report["owner"] != row["message"]["speaker"]:
                continue
            if kind == "report.retract":
                reports.remove(report)
            else:
                for change in proposal["changes"]:
                    if change["op"] == "clear":
                        report.pop(change["field"], None)
                    else:
                        report[change["field"]] = change.get("value", "unknown")
                report["revision"] += 1
                report["_time"] = observed_at
                report["message_id"] = row["message"]["id"]


class Inference:
    def __init__(self, catalog):
        self.catalog = catalog
        self.loaded = None

    def __call__(self, checkpoint_path, backend, row):
        offline_environment()
        from model import choose_device, envelope, load_checkpoint, predict_rows, read_checkpoint

        key = (checkpoint_path, backend)
        if self.loaded is None or self.loaded[0] != key:
            self.loaded = None
            device = choose_device(backend, 2)
            checkpoint = read_checkpoint(checkpoint_path)
            metadata = checkpoint["metadata"]
            compatible(DEFAULT_BASE, metadata)
            model = load_checkpoint(DEFAULT_BASE, checkpoint, device)
            self.loaded = key, model, device, metadata["model_id"]
        _, model, device, model_id = self.loaded
        started = time.perf_counter()
        _, predictions = next(predict_rows(model, [row], self.catalog, 32, device, 0.0, 0.35))
        result = envelope(row, predictions, self.catalog, model_id, 3)
        return result, (time.perf_counter() - started) * 1000


class Playground:
    def __init__(self, root, catalog, backend, checkpoint):
        self.root = root
        self.catalog = catalog
        self.infer = Inference(catalog)
        self.worker = ThreadPoolExecutor(max_workers=1, thread_name_prefix="chat-inference")
        self.pending = None
        self.sequence = 0
        self.generation = 0
        self.history, self.reports, self.cues = [], [], []
        self.catalog_names = {MAP_NAMES.get(key, key): key for key in catalog.maps}
        self.paths = saved_checkpoints()
        default = "Seed checkpoint"
        if checkpoint:
            default = checkpoint.name
            self.paths[default] = checkpoint
        self.selected = tk.StringVar(value=default)
        self.backend = tk.StringVar(value=backend.upper())
        self.map_name = tk.StringVar(value=next(iter(self.catalog_names)))
        self.speaker = tk.StringVar(value="You")
        self.message = tk.StringVar()
        self.starter = tk.StringVar()
        self.status = tk.StringVar()
        self.active = tk.StringVar(value="No active reports")
        root.title("Team Chat Playground")
        root.geometry("1010x670")
        root.minsize(790, 515)
        root.protocol("WM_DELETE_WINDOW", self.close)
        self.build()
        self.set_status("Ready")
        self.entry.focus_set()

    @property
    def map_id(self):
        return self.catalog_names[self.map_name.get()]

    def build(self):
        surface = ttk.Frame(self.root, padding=(16, 14))
        surface.pack(fill="both", expand=True)
        ttk.Label(surface, text="Team Chat Playground", font=("Segoe UI", 19, "bold")).pack(anchor="w", pady=(0, 10))
        picks = ttk.Frame(surface)
        picks.pack(fill="x")
        picks.columnconfigure(0, weight=3)
        picks.columnconfigure(1, weight=2)
        for column, (label, variable, values, width) in enumerate((
            ("Checkpoint", self.selected, list(self.paths), 30),
            ("Battleground", self.map_name, list(self.catalog_names), 19),
            ("Device", self.backend, ["GPU (CUDA)", "CPU"], 12),
        )):
            ttk.Label(picks, text=label).grid(row=0, column=column, sticky="w", padx=(0, 8))
            combo = ttk.Combobox(picks, textvariable=variable, values=values, width=width, state="readonly")
            combo.grid(row=1, column=column, sticky="ew", padx=(0, 8))
            combo.bind("<<ComboboxSelected>>", self.map_changed if column == 1 else self.settings_changed)
            if column == 0:
                self.checkpoint_menu = combo
        self.backend.set("GPU (CUDA)" if self.backend.get() == "CUDA" else "CPU")
        ttk.Button(picks, text="Refresh checkpoints", command=self.refresh).grid(row=1, column=3, padx=(0, 6))
        ttk.Button(picks, text="Open weights…", command=self.browse).grid(row=1, column=4)
        context = ttk.Frame(surface)
        context.pack(fill="x", pady=(12, 8))
        ttk.Label(context, text="Load example").pack(side="left", padx=(0, 6))
        sample = ttk.Combobox(context, textvariable=self.starter, values=list(STARTERS), state="readonly", width=20)
        sample.pack(side="left")
        sample.bind("<<ComboboxSelected>>", self.load_starter)
        ttk.Button(context, text="Clear conversation", command=self.clear).pack(side="right")
        self.tabs = ttk.Notebook(surface)
        self.tabs.pack(fill="both", expand=True)
        self.chat_view = self.text_tab("Conversation", wrap="word")
        self.json_view = self.text_tab("Model output", wrap="none")
        ttk.Label(surface, textvariable=self.active, wraplength=735).pack(anchor="w", pady=(8, 4))
        composer = ttk.Frame(surface)
        composer.pack(fill="x", pady=(3, 6))
        ttk.Label(composer, text="Speaker").pack(side="left", padx=(0, 5))
        ttk.Entry(composer, textvariable=self.speaker, width=12).pack(side="left", padx=(0, 8))
        self.entry = ttk.Entry(composer, textvariable=self.message)
        self.entry.pack(side="left", fill="x", expand=True, padx=(0, 8))
        self.entry.bind("<Return>", self.send)
        self.send_button = ttk.Button(composer, text="Interpret", command=self.send)
        self.send_button.pack(side="right")
        ttk.Label(surface, textvariable=self.status, wraplength=735).pack(anchor="w")

    def text_tab(self, label, wrap):
        tab = ttk.Frame(self.tabs)
        self.tabs.add(tab, text=label)
        tab.columnconfigure(0, weight=1)
        tab.rowconfigure(0, weight=1)
        view = tk.Text(tab, wrap=wrap, state="disabled", padx=12, pady=10, borderwidth=0,
                       font=("Consolas" if wrap == "none" else "Segoe UI", 10))
        view.grid(row=0, column=0, sticky="nsew")
        scroll = ttk.Scrollbar(tab, command=view.yview)
        scroll.grid(row=0, column=1, sticky="ns")
        view.configure(yscrollcommand=scroll.set)
        if wrap == "none":
            scroll_x = ttk.Scrollbar(tab, orient="horizontal", command=view.xview)
            scroll_x.grid(row=1, column=0, sticky="ew")
            view.configure(xscrollcommand=scroll_x.set)
        return view

    @staticmethod
    def show(view, text, append=False):
        view.configure(state="normal")
        if not append:
            view.delete("1.0", "end")
        view.insert("end", text)
        if append:
            view.see("end")
        view.configure(state="disabled")

    def set_status(self, text):
        self.status.set(text)

    def refresh(self):
        self.paths.update(saved_checkpoints())
        self.checkpoint_menu.configure(values=list(self.paths))
        self.set_status("Saved checkpoints refreshed")

    def browse(self):
        file = filedialog.askopenfilename(initialdir=OUTPUT, filetypes=[("Checkpoint", "*.pt")])
        if file:
            path = Path(file)
            key = f"{path.parent.name} / {path.name}"
            self.paths[key] = path
            self.checkpoint_menu.configure(values=list(self.paths))
            self.selected.set(key)
            self.settings_changed()

    def settings_changed(self, _event=None):
        if self.pending is None:
            self.set_status(f"{self.selected.get()} · {self.backend.get()}")

    def map_changed(self, _event=None):
        self.clear()

    def clear(self):
        self.history.clear()
        self.reports.clear()
        self.cues.clear()
        self.generation += 1
        self.starter.set("")
        self.show(self.chat_view, "")
        self.show(self.json_view, "")
        self.show_reports()
        if self.pending is None:
            self.set_status("Ready")

    def site(self, site_id):
        return self.catalog.maps[self.map_id][site_id][0]

    def load_starter(self, _event=None):
        selected = self.starter.get()
        map_id, previous, text, report = STARTERS[selected]
        self.map_name.set(next(name for name, key in self.catalog_names.items() if key == map_id))
        self.clear()
        self.starter.set(selected)
        self.speaker.set("You")
        self.message.set(text)
        when = time.monotonic() - 3
        if previous:
            name = "Mira" if selected == "Follow a bot" else "You"
            source = "bot" if name == "Mira" else "player"
            self.history.append({"id": "example", "speaker": name, "text": previous, "source": source, "_time": when})
            self.show(self.chat_view, f"{name}  {previous}\n\n", append=True)
        if report:
            self.reports.append({"id": "r17", "owner": "You", "message_id": "example", "revision": 1,
                                 **deepcopy(report), "_time": when})
        if selected == "Follow a bot":
            self.cues.append({"actor": "Mira", "kind": "heading", "site": "blacksmith", "from_site": "farm"})
            self.show(self.chat_view, "Visible cue  Mira is heading from Farm to Blacksmith.\n\n", append=True)
        self.show_reports()
        self.entry.focus_set()
        self.entry.selection_range(0, "end")

    @staticmethod
    def count_text(count):
        if isinstance(count, dict):
            return str(count["min"]) if count["min"] == count["max"] else f"{count['min']}–{count['max']}"
        return count or ""

    def show_reports(self):
        entries = [f"{item['owner']} · {self.site(item['site'])} {self.count_text(item.get('count'))}".rstrip()
                   for item in self.reports]
        self.active.set("Active reports  " + "  |  ".join(entries) if entries else "No active reports")

    def describe(self, proposal):
        values = [self.site(proposal[field]) for field in ("site",) if field in proposal]
        if "count" in proposal:
            values.append(f"{self.count_text(proposal['count'])} enemies")
        values.extend(proposal[field].title() for field in ("role", "actor") if field in proposal)
        for field, prefix in (("instead_of", "instead of"), ("from_site", "from")):
            if field in proposal:
                values.append(f"{prefix} {self.site(proposal[field])}")
        if "report" in proposal:
            target = proposal["report"]["report_id"]
            report = next((item for item in self.reports if item["id"] == target), None)
            values.append(self.site(report["site"]) if report else target)
        for change in proposal.get("changes", []):
            if change["field"] == "site":
                values.append(f"move to {self.site(change['value'])}")
            else:
                values.append({"clear": "clear count", "set_unknown": "count unknown"}.get(
                    change["op"], f"count {self.count_text(change.get('value'))}"))
        kind = proposal["kind"]
        return " · ".join([KIND_NAMES.get(kind, kind), *values])

    def send(self, _event=None):
        if self.pending is not None:
            return
        speaker, text = self.speaker.get().strip(), self.message.get().strip()
        self.sequence += 1
        row = snapshot(self.map_id, self.history, self.reports, self.cues, speaker, text, self.sequence)
        try:
            validate_row(row, self.catalog, labeled=False)
            checkpoint = self.paths[self.selected.get()]
            if not checkpoint.is_file():
                raise ValueError(f"Checkpoint does not exist: {checkpoint.name}")
        except (ValueError, OSError) as error:
            self.set_status(str(error))
            return
        backend = "cuda" if self.backend.get() == "GPU (CUDA)" else "cpu"
        self.show(self.chat_view, f"{speaker}  {text}\n", append=True)
        self.message.set("")
        self.set_status("Interpreting…")
        self.send_button.state(["disabled"])
        self.pending = self.worker.submit(self.infer, checkpoint, backend, row)
        self.root.after(35, self.poll, row, self.generation, time.monotonic(), backend)

    def poll(self, row, generation, when, backend):
        if not self.pending.done():
            self.root.after(35, self.poll, row, generation, when, backend)
            return
        future, self.pending = self.pending, None
        self.send_button.state(["!disabled"])
        if generation != self.generation:
            self.set_status("Ready")
            return
        try:
            result, elapsed_ms = future.result()
        except Exception as error:
            self.show(self.chat_view, f"    Inference failed: {error}\n\n", append=True)
            self.set_status("Try again or choose another device or checkpoint")
            return
        for clause in result["clauses"]:
            proposal = clause.get("proposal", {"kind": clause["status"]})
            self.show(self.chat_view, f"    {self.describe(proposal)}\n", append=True)
        self.show(self.chat_view, "\n", append=True)
        self.show(self.json_view, json.dumps(result, ensure_ascii=False, indent=2))
        self.history.append({**row["message"], "_time": when})
        del self.history[:-MAX_HISTORY]
        apply_preview(row, result, self.reports, when)
        self.show_reports()
        self.set_status(f"{result['model_id']} · {backend.upper()} · {elapsed_ms:.0f} ms")

    def close(self):
        self.worker.shutdown(wait=False, cancel_futures=True)
        self.root.destroy()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--device", choices=("cuda", "cpu"), default="cuda")
    parser.add_argument("--checkpoint", type=Path)
    args = parser.parse_args()
    root = tk.Tk()
    Playground(root, Catalog(HERE / "catalog.json"), args.device, args.checkpoint)
    root.mainloop()


if __name__ == "__main__":
    main()
