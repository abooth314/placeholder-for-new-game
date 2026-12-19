"""Train independent responses to visible equipment on balanced native duels.

The opponent roster is an experimental control only. The policy receives
observation features, including the physical loadout, never a scenario code.
"""
from layout import OFFSETS, ROLES

CUES = ("shield","bow","heal","rune","judgment","sneak")
MODES = tuple("vs-"+k for k in CUES)


def dimensions(mode,role,*,tight=False):
    index = MODES.index(mode)
    start = OFFSETS["exchange"] + index*32
    pairs = []

    def term(name,out,features):
        if not 0<=out<25 or any(not 0<=i<32 for i,z in features):
            raise ValueError("Bad exchange coordinate")
        pairs.append((name,[(role,start+out*192+i,s) for i,s in features]))

    if tight:
        if role!=1:
            raise ValueError("Short-range bow search requires the archer")
        # Each input is zero at ten metres and beyond. This keeps learned
        # outdoor lead, loft and draw timing intact at longer distances.
        for i in (1,2):
            for out,scale in ((1,.048),(2,2.6),(3,2.3),(4,21.),(5,22.),(8,19.),(10,16.)):
                term(f"close.{out}.{i}",out,[(i,scale)])
        for out,scale in ((0,.095),(3,2.7),(2,1.6)):
            term(f"cross.{out}",out,[(19,scale)])
        for out,scale in ((2,2.2),(3,1.9),(4,20.),(8,20.),(10,19.)):
            term(f"ready.{out}",out,[(29,scale)])
        return pairs

    if mode in ("vs-bow","vs-rune","vs-heal") and role in (0,5,6):
        # Native sprint eligibility competes with jumping, attack recovery
        # and stealth. Correlated perturbations let search try the whole
        # transition instead of relying on coincident independent mutations.
        # Each coefficient starts at zero. Both signs are sampled and the
        # original pilot remains a candidate in every generation.
        def joint(name, changes):
            pairs.append((name,[(role,start+out*192+i,s) for out,i,s in changes]))
        common=[(2,4,2.8),(2,7,1.25),(3,16,1.6),(5,4,34.),(5,7,21.),
                (4,0,-28.),(4,4,-23.),(10,4,-27.)]
        if role==0:
            common.extend([(6,4,-48.),(6,3,-39.),(6,2,-31.),(24,4,-42.)])
            term("shield.timing",6,[(0,-29.),(8,49.)])
            term("shield.travel",6,[(3,36.),(2,33.)])
            term("thrust.approach",24,[(4,-34.),(6,35.)])
        elif role==5:
            common.extend([(11,4,-41.),(13,4,-25.)])
            term("judgment.time",11,[(2,37.),(3,-35.)])
        else:
            common.extend([(21,4,-38.),(22,4,-25.)])
            term("conceal.time",21,[(2,32.),(3,-31.)])
        joint("transition",common)
        for i in (4,7,14,20):
            joint(f"stride.{i}",[(5,i,23.),(4,i,-23.)])
        term("march.forward",2,[(4,3.),(6,-1.4)])
        term("march.face",3,[(16,2.9)])
        term("march.cross",3,[(18,2.4)])
        term("march.burst",5,[(3,29.),(2,32.),(1,-15.)])
        term("jump.dodge",4,[(0,-27.),(8,41.)])
        term("melee",10,[(1,31.),(6,21.),(4,-22.)])
        term("intercept",0,[(16,.37),(18,.38)])
        for i in (1,2,3):
            term(f"step.{i}",3,[(i,1.4)])
            term(f"close.{i}",2,[(i,1.8)])
        for i in (24,25,26,27):
            term(f"dodge.{i}",3,[(i,1.8)])
        return pairs

    # Axis-aligned and phase-conditioned movement.
    for out in (2,3):
        for feature in (0,1,2,3,4,6,8,9,11,14,24,25,26,27):
            term(f"move.{out}.{feature}",out,[(feature,1.22 if feature<16 else .88)])
    for feature in (0,3,4,8,14):
        term(f"sprint.{feature}",5,[(feature,17.)])
    for feature in (1,2,8,24):
        term(f"jump.{feature}",4,[(feature,13.)])
    # Lateral lead, aim across the frontal arc, and a vertical correction.
    for feature in (16,17,18,19):
        term(f"lead.{feature}",0,[(feature,.36 if role in (0,5,6) else .064)])
    for feature in (1,2,3):
        term(f"pitch.{feature}",1,[(feature,.055 if role in (1,2,3) else .23)])
    # The same binary controls as gameplay. Unsupported requests remain masked.
    controls = {
        0: {2:(1,4,8,9,22),6:(1,4,10),20:(1,10,29)},
        1: {4:(1,3,8,23,31),6:(1,4,30)},
        2: {6:(0,1,4,23),14:(1,8,12),15:(0,8,12)},
        3: {4:(1,3,23,31),6:(1,3,30),8:(1,3,28),16:(1,8)},
        5: {6:(1,4,10),7:(1,3,4,8,10),9:(1,3,4)},
        6: {6:(1,4),9:(1,2,10),10:(1,8),17:(1,3),18:(1,8,12)}
    }
    for action,features in controls[role].items():
        for i in features:
            term(f"request.{action}.{i}",4+action,[(i,15.)])
    return pairs


def scenarios(rng,mode,role,rounds,final,*,tight=False):
    # The six-way cross-mix offset in the native harness uses the numeric
    # role as an offset, even for noncontiguous indices 5 and 6.
    slot = MODES.index(mode)
    side = str(rng.choice(["","-reverse"]))
    other = "" if side else "-reverse"
    if tight:
        variants=("cross-mix-tight-long","cross-mix-long","cross-mix-tight-spar")
        if final:
            tasks=[task+orientation for task in variants for orientation in ("","-reverse")]
        else:
            extra=str(rng.choice(variants,p=(.35,.40,.25)))
            tasks=[variants[0]+side,extra+other]
    elif final:
        tasks = [task+orientation for task in ("cross-mix-long","cross-mix-range","cross-mix-spar")
                 for orientation in ("","-reverse")]
    else:
        extra = str(rng.choice(["-range","-range","-spar","-long"]))
        tasks = ["cross-mix-long"+side,"cross-mix"+extra+other]
    result = []
    for task in tasks:
        for _ in range(rounds):
            raw = int(rng.integers(2000000,99000000))
            seed = raw + (slot-role-raw)%len(ROLES)
            result.append((task,role,seed,1))
    return result


def check(mode,rows,*,panel=False):
    slot = MODES.index(mode)
    for row in rows:
        opponents = [a["role"] for a in row["start"] if a["team"]==1]
        if opponents!=[ROLES[slot]] or len(row["signals"])!=len(CUES):
            raise ValueError("Incorrect training opponent")
        if any(n and i!=slot for i,n in enumerate(row["signals"])):
            raise ValueError("Active equipment cues differ from the training target")
    # An unseen foe gives no cues. Keep those episodes in training and score
    # them normally. Require positive exposure before exporting a winner.
    if panel and not any(row["signals"][slot] for row in rows):
        raise ValueError("No measured exposure to the requested equipment")
