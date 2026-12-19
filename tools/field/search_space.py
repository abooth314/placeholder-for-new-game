"""Structured perturbations of actual Field neural coefficients.

A dimension can change several weights together, e.g. favor one control
while reducing the competing control. The game receives only regular weights.
"""
import math
import exchange
from layout import EXTRA, OFFSETS, ROLES

# Row-major offsets relative to Weights::priority. Every parameter can be
# reconstructed from the candidate manifest. Biases follow the weight rows.
MANEUVER, COORDINATION, TACTICS, UTILITY = (OFFSETS[k] for k in ("maneuver","coordination","tactics","utility"))
PURSUIT, NAVIGATION, TRAJECTORY, STRATEGY = (OFFSETS[k] for k in ("pursuit","navigation","trajectory","strategy"))
ADAPTATION = OFFSETS["adaptation"]
FORMATION, POSTURE, OPPORTUNITY, COMMITMENT = (OFFSETS[k] for k in ("formation","posture","opportunity","commitment"))
SHAPES = {OFFSETS[key]: shape for key, shape in EXTRA.items()}


def response(output, feature):
    # Response: look x2, movement x2, 21 independent request logits.
    width,height = EXTRA["response"]
    if not 0 <= output < height or (feature is not None and not 0 <= feature < width):
        raise ValueError("Out-of-bounds response connection")
    return OFFSETS["response"] + (height*width+output if feature is None else output*width+feature)


def dimensions(mode, role):
    if mode in exchange.MODES:
        return exchange.dimensions(mode,role)
    basis = []
    def delta(name, changes):
        basis.append((name,changes))
    def control(roles, name, out, features):
        delta(name,[(r,response(out,f),scale) for r in roles for f,scale in features])
    def movement(r,name,out,features):
        layer([r],MANEUVER,64,name,out,features)
    def utility(r,name,action,features):
        layer([r],UTILITY,16,name,action,features)
    def layer(roles,base,width,name,out,features):
        expected,height=SHAPES[base]
        if width!=expected or not 0<=out<height or any(not 0<=f<width for f,_ in features):
            raise ValueError(f"Bad layer index in {name}")
        delta(name,[(r,base+width*out+f,scale) for r in roles for f,scale in features])

    def vector(roles, name, index, magnitude, across=False):
        # Couple the two projections of a tangent direction, either parallel
        # or at right angles. A sampled weight may have either sign.
        if not 0<=index<EXTRA["formation"][0]//2:
            raise ValueError("Bad formation vector")
        delta(name,[(r,FORMATION+64*axis+2*index+(axis^int(across)),
                     magnitude*(-1 if across and not axis else 1))
                    for r in roles for axis in range(2)])

    if mode=="salvo":
        # Learn a common target policy and independent close-range commitments.
        # The opportunity and posture tensors are evaluated only with allies or
        # multiple visible opponents. Restrict utility edits to team columns.
        for label,f,scale in (("wounded",0,3.4),("finish",1,4.),("bow",2,4.6),
                              ("caster",3,3.7),("healer",4,3.4),("guard",5,2.5),
                              ("attention",8,4.),("exposed",10,2.1),("persist",12,1.8),
                              ("reach",13,2.5),("distance",15,2.6),("assist",28,4.3),
                              ("busy",30,2.1),("in_reach",31,2.6)):
            layer([0,1,3,5,6],OPPORTUNITY,32,f"share.{label}",0,[(f,scale)])
        for f in (8,13,14,15,27):
            layer([0,5,6],OPPORTUNITY,32,f"line.{f}",0,[(f,3.7)])
        for f in (2,3,4,9,14):
            layer([1,3],OPPORTUNITY,32,f"support.{f}",0,[(f,2.5)])
        # Through a crowded lane the learner can choose a quick shot over a
        # charged shot. Cancel neither an existing draw nor the release mask.
        for f in (0,1,3,20):
            delta(f"charge.{f}",[(3,POSTURE+10*32+f,13.),(3,POSTURE+12*32+f,-12.)])
        for action in (0,1,3,9):
            for f in (1,9):
                utility(3,f"caster.{action}.{f}",action,[(f,3.7)])
        for action in (0,1,6,9):
            utility(6,f"blade.{action}",action,[(1,3.2)])
        for r in (1,3):
            for f in (0,1,3,5):
                vector([r],f"step.{r}.{f}",f,.6)
        return basis

    if mode=="opener":
        # The learner bids against its own fight head. It can preserve or
        # break stealth and time strikes using only its local observations.
        for cue,label in ((17,"hidden"),(44,"closing"),(16,"windup"),(21,"aspect")):
            for output,scale in ((5,12.),(10,19.),(14,11.)):
                control([role],f"{label}.{output}",output,[(cue,scale)])
        for cue in (4,12,13,16,32,37,49):
            movement(role,f"primary.{cue}",10,[(cue,18.)])
        for cue in (4,12,13,21,32):
            movement(role,f"advance.{cue}",2,[(cue,1.1)])
            movement(role,f"sidestep.{cue}",3,[(cue,.93)])
        for cue in (12,13,17):
            movement(role,f"sprint.{cue}",5,[(cue,16.)])
        return basis

    if mode=="escort":
        # Attention to a visible carrier, who is nearer to a pickup, and
        # whether to continue a trip under pressure are independent bids.
        # These columns are disconnected outside a contested flag scene.
        def bid(roles,group,row,f,m):
            layer(roles,OFFSETS["escort"],32,f"{group}.{row}.{f}",row,[(f,m)])
        for f in (8,10,11):
            bid([0,1,3,5,6],"threat",0,f,6.)
        for f in (8,9,10):
            bid([2],"support",0,f,6.)
        for f in (12,13,14,15,16,17,18,19,20,21,22,23):
            bid(ROLES,"destination",1,f,4.2)
        for f in (0,1,2,3,4,5,6,7,8,10,12,13,15,16,17,18,19,20,21,24,25,26,27,28,29,30):
            bid(ROLES,"commit",2,f,16. if f in (0,2,12) else 10.)
        for group,roles in (("back",[1,2,3]),("line",[0,5]),("runner",[6])):
            for f in (0,1,12,19,25):
                bid(roles,group,2,f,11.)
    if mode=="flank":
        for f in (0,1,2,3,4,6,7,9,11,12,13,14,15,16,17,18,19,20,21,22,23,28,29,30):
            vector([6],f"approach.{f}",f,1.16 if f<16 else 1.45)
        for f in (1,6,18,19):
            vector([6],f"outside.{f}",f,1.25,True)
        for f in (0,1,2,3,4,8,10,11,12,13,14,15,16,17,18,19,20,21,22,23):
            layer([6],OPPORTUNITY,32,f"prefer.{f}",0,[(f,3.8)])
        for action,features in ((1,[1,2,5,10,11]),(6,[8,9,10,17]),(7,[9,10]),
                                (17,[0,8,25]),(18,[6,14,24])):
            for f in features:
                layer([6],POSTURE,32,f"permission.{action}.{f}",4+action,[(f,14.)])

    if mode=="formation":
        for name,roles,features in (
            ("line",[0,5],[0,1,2,3,4,5,6,7,10,12,13,14,15,28,29]),
            ("range",[1,3],[0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,28,29,30]),
            ("support",[2],[0,1,2,3,4,5,7,10,12,14,24,25,26,27,28,29,31])):
            for f in features:
                vector(roles,f"{name}.vector.{f}",f,1.02)
            for f in (1,2,4,6):
                vector(roles,f"{name}.circle.{f}",f,.8,True)
            for f in (1,4,6,7):
                layer(roles,POSTURE,32,f"{name}.sprint.{f}",5,[(f,14.)])

    if mode=="concentrate":
        for name,roles in (("line",[0,5]),("range",[1,3])):
            for f in (*range(16),24,25,26,27,28,29,30,31):
                layer(roles,OPPORTUNITY,32,f"{name}.priority.{f}",0,[(f,3.)])
        for r in (1,3,2):
            for f in (1,3,4,6):
                layer([r],POSTURE,32,f"{r}.urgency.{f}",4,[(f,12.)])
            for f in (12,13,21,22):
                layer([r],POSTURE,32,f"{r}.shoot.{f}",10,[(f,10.)])

    if mode=="commit":
        # Whether to accept a channeling task while contacts are visible.
        # Previous intent and pressure are observations of the pilot itself.
        for name,roles in (("line",[0,5]),("range",[1,3]),("support",[2]),("scout",[6])):
            for f in (0,1,2,4,5,6,10,11,12,16,18,20,21,23,26,27):
                layer(roles,COMMITMENT,32,f"{name}.commit.{f}",0,[(f,10.5)])
        for f in (7,8,9,13,14,15,17,19,22,24,25,28,29,30,31):
            layer(ROLES,COMMITMENT,32,f"plan.{f}",0,[(f,10.)])

    if mode=="charge":
        if role!=3:
            raise ValueError("Charge calibration requires the Arcanist")
        # The current mana, range, target health and incoming threat
        # inform a choice of Primary (charge) vs Quick. The dispatcher
        # retains control of the commitment, cost, cooldown and release.
        for i,scale in ((None,9.),(1,10.),(9,9.),(11,8.),(15,7.),(19,6.),(42,6.),(45,14.)):
            delta(f"charge.style.{i}",[(3,response(10,i),scale),(3,response(12,i),-scale)])
        for i,scale in ((12,6.),(13,10.),(9,6.),(15,5.),(45,7.)):
            control([3],f"charge.release.{i}",8,[(i,scale)])
        return basis

    if mode=="stabilize":
        if role!=3:
            raise ValueError("Bolt stabilization requires the Arcanist")
        # Yaw only. The range routine can never alter the pilot's controls
        # through a weight attached directly to the movement head.
        for i,scale in ((0,.30),(1,.12),(2,.09),(3,.14),(4,.14),(5,.11),(6,.09),
                        (8,.10),(9,.10),(10,.10),(11,.07),(12,.12),(13,.10),(14,.10)):
            layer([3],OFFSETS["stabilize"],32,f"stabilize.side.{i}",0,[(i,scale)])
        return basis

    if mode=="cast":
        if role!=3:
            raise ValueError("Casting lanes require the Arcanist")
        # A reversal near a release can change the velocity inherited by
        # the projectile. Let the controller associate lateral lead with
        # the same clock inputs that drive its own evasive movement.
        for i,scale in ((8,.17),(11,.13),(12,.12),(13,.055)):
            layer([3],TRAJECTORY,24,f"cast.self.{i}",0,[(i,scale)])
        for i in range(40,46):
            movement(3,f"cast.clock.{i}",0,[(i,.072 if i<42 else .042)])
        for i in (56,57):
            control([3],f"cast.ranged.{i}",0,[(i,.043)])
        return basis

    if mode=="bolt":
        if role!=3:
            raise ValueError("Bolt calibration requires the Arcanist")
        # Compare lateral lead, shooter velocity and tracking history.
        # Only the two look axes can change during this experiment.
        for i,scale in ((0,.070),(3,.05),(4,.09),(5,.055),(8,.185),(11,.10),(12,.14),(13,.067)):
            layer([3],TRAJECTORY,24,f"bolt.side.{i}",0,[(i,scale)])
        for i,scale in ((2,.075),(7,.085),(10,.125),(15,.075),(16,.033),(19,.051),(21,.020)):
            layer([3],TRAJECTORY,24,f"bolt.vertical.{i}",1,[(i,scale)])
        for i,scale in ((0,.094),(2,.21),(3,.10),(4,.19),(6,.15),(8,.17),(9,.20),(10,.061)):
            layer([3],ADAPTATION,32,f"bolt.turn.{i}",0,[(i,scale)])
        return basis

    if mode=="draw":
        if role!=1:
            raise ValueError("The physical bow range requires an Archer")
        # Change only the Release request. A hit is scored by the actual
        # weapon. Include ordinary targets and those that expose equipment.
        for f,scale in ((1,6.),(4,9.),(17,4.),(18,4.),(19,6.)):
            layer([1],PURSUIT,32,f"draw.pursuit.{f}",8,[(f,scale)])
        for f,scale in ((3,7.),(6,3.),(15,4.),(19,4.)):
            layer([1],MANEUVER,64,f"draw.range.{f}",8,[(f,scale)])
        for f,scale in ((1,3.),(13,12.),(44,5.)):
            control([1],f"draw.state.{f}",8,[(f,scale)])
        for cue in (0,1,5):
            layer([1],OFFSETS["exchange"],192,f"draw.equipment.{cue}",8,[(cue*32+4,10.)])
        return basis

    if mode=="weave":
        if role!=1:
            raise ValueError("The physical bow range requires an Archer")
        # Condition lead on the recent direction history, including elapsed
        # time and distance after repeat reversals. No changes to the base
        # trajectory, straight-line lead, movement, draw or release.
        for f,scale in enumerate((.09,.11,.23,.11,.18,.19,.24,.16,.34,.37)):
            layer([1],ADAPTATION,32,f"weave.side.{f}",0,[(f,scale)])
        for f,scale in ((12,.035),(13,.041),(14,.061),(15,.026)):
            layer([1],ADAPTATION,32,f"weave.depth.{f}",1,[(f,scale)])
        return basis

    if mode=="stride":
        if role!=1:
            raise ValueError("The physical bow range requires an Archer")
        # Own movement at the camera and in the target-relative basis.
        # The first eight target-velocity connections are held fixed.
        for out,pairs in enumerate((
                [(8,.30),(11,.23),(12,.36),(13,.24)],
                [(9,.080),(10,.19),(14,.082),(15,.20)])):
            for f,scale in pairs:
                layer([1],TRAJECTORY,24,f"stride.{out}.{f}",out,[(f,scale)])
        for out,f,scale in ((0,61,.17),(1,60,.047)):
            control([1],f"stride.camera.{f}",out,[(f,scale)])
        return basis

    if mode in ("loft","juke"):
        if role!=1:
            raise ValueError("The physical bow range requires an Archer")
        # Tune the existing aim connections. No range, target velocity
        # or heading is supplied to the game by the optimizer.
        if mode=="loft":
            for out,pairs in enumerate((
                [(3,.045),(4,.09),(5,.06),(23,.09)],
                [(1,.026),(6,.03),(7,.08),(16,.06),(17,.065),(19,.054),(22,.014)])):
                for f,scale in pairs:
                    layer([1],TRAJECTORY,24,f"loft.{out}.{f}",out,[(f,scale)])
            for f,scale in ((10,.022),(11,.016)):
                layer([1],ADAPTATION,32,f"pace.{f}",0,[(f,scale)])
        else:
            for f,scale in enumerate((.13,.17,.19,.1,.16,.21,.24,.16,.21,.26)):
                layer([1],ADAPTATION,32,f"juke.{f}",0,[(f,scale)])
            for f in (12,13,14,15):
                layer([1],ADAPTATION,32,f"rise.{f}",1,[(f,.048)])
        return basis

    if mode=="evasion":
        if role!=1:
            raise ValueError("The physical bow range requires an Archer")
        for out, pairs in (
                (0,[(0,.18),(1,.25),(2,.23),(3,.14),(4,.15),(5,.23),(6,.25),(7,.18),
                    (8,.25),(9,.18),(10,.027),(11,.015)]),
                (1,[(12,.055),(13,.043),(14,.061),(15,.042)]),
                (2,[(16,.72),(17,.74),(18,.86),(19,.45),(20,.63),(21,.91),(22,.68),
                    (24,.65),(25,.73),(28,.68),(29,.65),(30,.77)]),
                (3,[(0,.85),(2,1.3)]),(5,[(21,14.),(30,13.)]),
                (8,[(18,4.5),(23,6.),(26,4.7),(31,3.6)])):
            for f,scale in pairs:
                layer([1],ADAPTATION,32,f"course.{out}.{f}",out,[(f,scale)])

    if mode=="precision":
        if role!=1:
            raise ValueError("The physical bow range requires an Archer")
        # Independent target and shooter velocity connections. The upper
        # rows turn, the second row adjusts elevation. Units are learned
        # pre-squash actions, not radians or world-space directions.
        for out, changes in enumerate((
            [(0,.036),(3,.04),(4,.065),(5,.095),(8,.26),(11,.11),(12,.17),(13,.16),(23,.17)],
            [(1,.046),(2,.061),(6,.049),(7,.15),(9,.044),(10,.26),(14,.049),(15,.16),
             (16,.12),(17,.13),(18,.16),(19,.066),(20,.095),(21,.032),(22,.029)])):
            for i,scale in changes:
                layer([1],TRAJECTORY,24,f"aim.{out}.{i}",out,[(i,scale)])

    if mode=="pursuit":
        # Train on the cost of leaving a living opponent beyond effective
        # range. Features for actual armed opponents stay off in unarmed lanes.
        for name,roles in (("melee",[0,5,6]),("back",[1,3]),("support",[2])):
            for out, pairs in ((2,[(1,1.15),(7,1.25),(9,.94),(14,.78),(20,1.12)]),
                               (3,[(24,.82),(25,.82)]),
                               (5,[(2,22.),(7,15.),(9,18.),(16,13.),(20,14.)])):
                for f,s in pairs:
                    layer(roles,PURSUIT,32,f"{name}.{out}.{f}",out,[(f,s)])
        for r in (1,3):
            for f in (1,4,7,12,13,17,18):
                delta(f"rhythm.{r}.{f}",[(r,PURSUIT+8*32+f,16.),(r,PURSUIT+10*32+f,-16.)])
        for f in (26,27):
            layer([2],PURSUIT,32,f"heal.{f}",2,[(f,.75)])
    if mode=="advance":
        for k in (0,2,4,6):
            delta(f"walk.{k}",[(r,NAVIGATION+(2+axis)*32+k+axis,1.12 if k<4 else .55)
                                for r in ROLES for axis in range(2)])
        for out,f in ((17,8),(5,14),(5,15),(5,20),(7,17),(7,22)):
            layer(ROLES,NAVIGATION,32,f"navigate.{out}.{f}",out,[(f,16.)])
        for name,roles in (("front",[0,5,6]),("rear",[1,3]),("support",[2])):
            for f in (0,2,4,5,6,8,9,11,12,13,16,17,18,20,22):
                layer(roles,STRATEGY,24,f"{name}.goal.{f}",0,[(f,8.5)])
        for r in ROLES:
            layer([r],NAVIGATION,32,f"dash.{r}",5,[(13,12.)])
    if mode=="archery":
        # Predictive corrections to the learned aim from observed motion.
        # Launch velocity and target steering are not game inputs.
        if role!=1:
            raise ValueError("The physical bow range requires an Archer")
        for name,f,scale in (("lateral",25,.056),("own",61,.26),("tracking",3,.18),
                             ("turn",27,.08),("bias",None,.011)):
            control([role],"bearing."+name,0,[(f,scale)])
        for name,f,scale in (("bias",None,.022),("range",1,.03),("near",2,.09),
                             ("own",60,.041),("closing",44,.033),("speed",55,.023)):
            control([role],"elevation."+name,1,[(f,scale)])
        for name,out,f,scale in (("draw",10,4,5.),("hold",8,12,5.),("charge",8,13,9.),
                                  ("aim",8,5,12.),("range",8,1,4.),("connect",8,55,5.),
                                  ("pursuit",2,1,.55),("steady",2,12,.35),
                                  ("side",3,25,.65),("approach",2,44,.62)):
            control([role],"rhythm."+name,out,[(f,scale)])
    if mode=="mastery":
        # The three bands distinguish opponents wielding short and long
        # weapons. Correlated changes let a candidate learn e.g. to change
        # direction on entering reach or to disengage during a windup.
        for axis in (2,3):
            for i,scale in [(12,.95),(13,.9),(14,.8),(16,.96),(17,.97),(18,.88),
                            (9,1.),(10,.8),(36,.65)]:
                movement(role,f"spacing.{axis}.{i}",axis,[(i,scale)])
        for i in (40,41):
            movement(role,f"weave.{i}",3,[(i,.92)])
        for i in (15,19,63):
            movement(role,f"chase.{i}",5,[(i,15.)])
        movement(role,"jump",4,[(9,13.),(38,4.)])
        if role in (0,5,6):
            for i,scale in [(4,.23),(8,.25),(33,.47),(37,.15)]:
                movement(role,f"yaw.{i}",0,[(i,scale)])
            movement(role,"sprint.close",5,[(4,9.)])
            movement(role,"strike",10,[(37,13.)])
        else:
            movement(role,"lead",0,[(33,.13)])
            movement(role,"drive",2,[(48,.65),(63,.65)])
        keys={
            0:[(2,4),(2,9),(2,6),(20,37),(9,4)],
            1:[(4,62),(6,4),(6,6),(10,4)],
            2:[(15,4),(15,6),(6,4),(14,4)],
            3:[(4,62),(6,4),(6,6),(8,0),(9,4),(16,17)],
            5:[(7,5),(7,17),(9,4),(11,29)],
            6:[(9,4),(10,5),(11,4),(17,6),(18,29)]
        }
        for action,f in keys[role]:
            movement(role,f"request.{action}.{f}",4+action,[(f,12.)])
        for skill in {0:[0],1:[0,1,2,9],2:[],3:[1,3,9],5:[0,8,10],6:[0,1,2,5,6,9]}[role]:
            utility(role,f"opportunity.{skill}",skill,[(12,4.),(13,1.5)])
    if mode=="cohesion":
        for name,roles in (("back",[1,3]),("front",[0,5,6])):
            for f,scale in [(0,1.6),(1,1.35),(2,3.5),(4,1.),(9,3.),(11,1.8),(12,2.),
                            (13,1.7),(14,2.4),(15,2.4),(16,2.4),(17,1.6),(18,1.2)]:
                delta(f"{name}.focus.{f}",[(r,COORDINATION+f,scale) for r in roles])
        for r in ROLES:
            for f,scale in [(20,.85),(22,.9),(23,.97),(24,.86)]:
                movement(r,f"advance.{r}.{f}",2,[(f,scale)])
            movement(r,f"side.{r}",3,[(20,.74)])
            movement(r,f"engage.{r}",5,[(23,14.)])
        for r,skills in [(1,[2,9]),(3,[3,9]),(6,[1,9])]:
            for k in skills:
                utility(r,f"windows.{r}.{k}",k,[(0,4.5)])
    if mode=="capture":
        for name,roles in (("front",[0,5,6]),("back",[1,3]),("support",[2])):
            for f,scale in [(1,10.),(2,9.),(3,10.),(5,9.),(6,10.),(8,12.),(12,11.),
                            (13,11.),(15,9.),(19,10.),(24,11.),(25,11.)]:
                delta(f"{name}.plan.{f}",[(r,TACTICS+f,scale) for r in roles])
        for r in ROLES:
            delta(f"run.{r}",[(r,TACTICS+1,10.)])
        for f,scale in [(0,1.6),(1,1.6),(4,1.25),(8,1.6),(9,2.),(20,2.),(21,2.)]:
            delta(f"post.{f}",[(r,COORDINATION+24+f,scale) for r in ROLES])
    if mode in ("duel","distance","skirmish","counter"):
        r = [role]
        ranged = role in (1,2,3)
        if mode != "distance":
            for f,scale in ((52,.7),(2,1.45),(44,.56),(39,.4),(41,.58),(60,.7)):
                control(r,"advance."+str(f),2,[(f,scale)])
            for f,scale in ((52,.6),(2,1.6),(39,.5),(44,.56),(61,.5)):
                control(r,"side."+str(f),3,[(f,scale)])
            if not ranged:
                control(r,"sprint",5,[(52,9.)])
                control(r,"flank",0,[(52,.075)])
                control(r,"swing",0,[(2,.18)])
                control(r,"anticipate",0,[(25,.21)])
                control(r,"loft",1,[(2,.18)])
        if ranged or mode != "duel":
            for f in (56,57,58,59):
                control(r,"evade."+str(f),3,[(f,.85)])
            for f in (56,58,53):
                control(r,"beat."+str(f),2,[(f,.65)])
            if ranged:
                control(r,"timing",0,[(25,.08)])
                control(r,"countermove",0,[(61,.11)])
                control(r,"sprint",5,[(53,9.)])
                control(r,"jump",4,[(56,11.),(57,4.)])
        if mode!="distance":
            extra = {
                0:[(2,52,14.),(2,39,11.),(9,52,10.),(20,52,13.)],
                1:[(4,12,9.),(6,53,13.),(10,53,12.)],
                2:[(15,52,9.),(6,52,4.)],
                3:[(4,12,7.),(8,52,11.),(6,53,10.),(9,52,10.)],
                5:[(7,52,14.),(9,52,11.),(6,52,6.)],
                6:[(9,52,12.),(10,52,11.),(17,52,10.),(6,52,6.)]
            }[role]
            for button,f,scale in extra:
                control(r,f"request.{button}.{f}",4+button,[(f,scale)])
    if mode in ("squad","rank","league"):
        for family,roles in (("rear",[1,3]),("front",[0,5,6])):
            for f,scale in ((3,1.65),(4,2.),(5,1.55),(15,.82),(26,1.45),(27,1.4),(28,1.45),(29,1.08),(31,.65)):
                delta(family+".priority."+str(f), [(r,f,scale) for r in roles])
        if mode in ("squad","league"):
            for r in ROLES:
                for out in (2,3):
                    for f,scale in [(19,.78),(20,.62)]:
                        control([r],f"formation.{r}.{out}.{f}",out,[(f,scale)])
            for j in (9,10,14,15):
                control([2],f"clergy.{j}",4+j,[(20,9.)])
    if not basis:
        raise ValueError(mode)
    return basis


def propose(basis, values, initial):
    changes = {}
    for (_,items),z in zip(basis,values,strict=True):
        for r,index,scale in items:
            if z == 0:
                continue
            adjusted = changes.setdefault(r,{})
            w = adjusted.get(index,float(initial[r][index])) + float(z)*scale
            if not math.isfinite(w):
                raise ValueError("Invalid coefficient")
            adjusted[index]=max(-60.,min(60.,w))
    return [{"role":r,"replace":sorted(entries.items())} for r,entries in sorted(changes.items())]
