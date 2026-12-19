"""Alternate supervision for objective choices, evaluated in native team games.

These functions operate on training tensors. Game controllers receive neither
the teacher nor the task name. Row identity, position on the map, the training
seed and the score used for selection are deliberately absent.
"""
import torch

FORMATIONS = ("original", "screen", "rotate", "press", "guard")
FIELD_PRACTICE = ("spread", "intercept", "column", "assault", "counter",
                  "rotation", "sortie", "rotation-sortie", "relief", "renewal")


def consultation(x, y, practice):
    """Renew useful answers as they age. A new alarm calls for an earlier update."""
    if practice=="renewal":
        opened,answered,age,alarm=x[:,1],x[:,2],x[:,3],x[:,4]
        current,near,danger,hard=x[:,5],x[:,6],x[:,8],x[:,9]
        # The actuator enforces the minimum interval, even if a question
        # would otherwise be desirable. A report expires at age 1.
        y[:,0]=.70 - 1.51*answered + age + .21*alarm + .08*near - .04*current
        y[:,0]-=.08*danger + 1.2*hard + 1.4*(1-opened)
    return y


def reinforcement(x, y, role, practice):
    """Vary how many responders remain at a site after an alarm.

    A distant skirmish may keep an advisory current for minutes. Train
    separate responses to that advisory and the actual public capture state.
    An unclaimed emergency still merits a response from the first volunteer.
    """
    first,empty,pair,excess,junior=x[:,0],x[:,8],x[:,9],x[:,10],x[:,11]
    own,opened,alarm,close=x[:,16],x[:,17],x[:,19],x[:,21]
    quiet_pair,extra,late=x[:,24],x[:,26],x[:,27]
    unclaimed,local,same=x[:,35],x[:,36],x[:,32]
    hard,danger,at,use=x[:,37],x[:,39],x[:,40],x[:,44]
    if "rotation" in practice:
        # Leave an initial watch. Let later arrivals and duplicate
        # specialists take the next objective rather than forming a queue.
        away=3.9*local+2.35*pair+2.35*excess+2.8*junior+1.4*late+.85*extra
        stay=2.4*unclaimed+2.1*empty+.65*alarm+1.4*first-.9*quiet_pair
        y[:,0]+=(stay-away-.9*same-.7*own+.9*opened)/12
    if "sortie" in practice:
        # Challenge visible opponents beyond melee reach, especially if
        # the post has support. Keep the option to finish a nearby claim.
        intercept=(2.6,3.8,2.7,3.4,0.,2.7,2.8)[role]
        y[:,1]+=1.3*use-intercept*danger-1.1*local-.7*close-.35*at-.65*x[:,42]+.6*hard
    if practice=="relief":
        # A volunteer has arrived, but there is not yet a pair. Favor
        # that post over another defended by several similar specialists.
        # Give an unanswered alarm priority even on the opposite flank.
        support,contested=x[:,14],x[:,18]
        held=x[:,25]
        help_score=2.6*(support-pair)+1.4*unclaimed+1.05*contested+.9*local
        rotate=1.8*excess+.9*junior+.65*late+1.4*same
        y[:,0]+=(help_score-rotate+.55*held)/12
        # The base dispatch head already reacts to approaching enemies.
        # Do not lure a distant guard into another volunteer's pursuit.
        y[:,1]+=.7*use-.6*hard-.45*x[:,42]-.6*danger+.24*at
    return y


def deployment(x, y, role, practice):
    """Counterfactual trips on a large map. Each label is in dispatch-head units."""
    first,side=x[:,2],x[:,4]
    near,close,use,own,alarm=x[:,15],x[:,16],x[:,17],x[:,18],x[:,23]
    danger,allies,foes,hp=x[:,25],x[:,26],x[:,27],x[:,28]
    hard,far=x[:,53],x[:,56]
    # A rider may cross an open road at speed. An archer can instead
    # dismount and shoot earlier, and a healer can remain behind a screen.
    response=(4.5,8.,6.,7.,0.,4.35,4.45)[role]
    travel=1.02+.28*x[:,24]-.12*far-response*danger-.5*hard-.63*foes+.3*hp
    travel+=use*1.52+.47*use*hard+.2*close
    if role==2:
        travel-=.8*allies+.25*foes
    if practice in ("column","counter"):
        # Keep a front line together on the central route and one
        # flank. Learn both choices so that opposite sides are comparable.
        lateral=side*(1 if practice=="column" else -1)
        concentrate=(1-first)*(.5+2.55*lateral-1.5*side.square())
        y[:,0]+=(concentrate+.65*alarm*near-.15*own)/12
    if practice=="assault":
        travel-=.72*far+.6*foes
    y[:,1]=travel
    return y


def choose(x, old, role, formation):
    # Sampled observations contain the contact and goal already selected by
    # the independent pointer heads. The fallback retains navigation lessons.
    contact, patient = x[:,0] > 0, x[:,3] > 0
    site, assault, use = x[:,6] > 0, x[:,8] > 0, x[:,11] > 0
    d, reach = 32*x[:,2], 24*x[:,26]
    allies, enemies = 4*x[:,14], 4*x[:,13]
    near, gap = 32*x[:,20], 32*x[:,31]
    at_goal, other = 4*x[:,21], 4*x[:,22]
    mine, theirs = x[:,23] > 0, x[:,24] > 0
    taking_damage, attacked = x[:,17] > 0, x[:,27] > 0
    health, progress = x[:,12], x[:,25]
    around, backup = 4*x[:,29], 4*x[:,30]
    goal = 32*x[:,35]
    committed = x[:,10] > 0
    # The pressure estimate uses observed numbers near the post. A public
    # assault meter can give a defender a deadline even without a visible foe.
    threat = (reach>0) & (d<reach+2.6) & (attacked | (x[:,33]>0))
    unarmed = (reach<.01) & (enemies<=1) & ~taking_damage
    alone = (allies==0) & (enemies<=1)
    open_lane = (near>6.2) & (gap>7.) & (other<=1)
    quiet = ~taking_damage & ~attacked
    defend = mine & assault & (quiet | (progress>.48) | (other<=at_goal))
    available = (at_goal<1) | ((at_goal<2) & (other>=1)) | committed
    covered = (backup>=around) & ((allies>=enemies) | (near>6))
    safe = quiet & ((near>6.8) | (around<=backup)) & (~threat | (at_goal>other))
    help_finish = use & ~taking_damage & (safe | unarmed | (other==0))
    finish = help_finish & ((at_goal<=1) | defend | theirs | (near>10))
    divert = quiet & open_lane & available & (goal < near*1.15)
    rescue = (enemies<=1) & (allies>=2) & quiet & ((near>9.5) | (gap>12) | unarmed)

    # A screen engages while a runner covers the remaining distance.
    # Different curricula vary the opportunity cost of leaving the fight.
    if formation=="screen":
        runner = role in (0,5,6)
        push = (near>13.) & (goal<23.) & available
        press = (goal<10.) & (near>4.5) & ((other<=at_goal) | covered)
        move = (divert | (runner & (push | press))) & quiet
    elif formation=="rotate":
        runner = role in (5,6)
        rotate = (other<1) & (near>6.) & (at_goal<=1) & (goal<22.)
        hold = committed & (near>3.5) & (goal<8.) & (at_goal<=2)
        move = (~threat & rotate & (runner | (role==0))) | (runner & (hold | (near>8.)))
        move |= divert & ((allies<2) | (near>18))
    elif formation=="press":
        runner = role in (0,5,6,3)
        move = (runner & ((near>6.) | ((goal<8.) & (around<=backup)))) | (divert & available)
        move &= ~taking_damage | (health>.78)
    elif formation=="guard":
        move = (divert & (goal<11)) | ((near>19) & (goal<near*.8) & (other==0))
    else:
        raise ValueError("Unknown team lesson")
    if role==2:
        # Stay in support range while the front line advances.
        move &= (allies<2) | (goal<7.)
    channel = defend | finish | move | rescue | unarmed | (alone & safe & open_lane & (goal<8.))
    target = torch.where(channel & ~patient,2,1)
    return torch.where(site & contact,target,old)


def assign(x, old, role, formation):
    # A stable assignment and closeness to the chosen post help avoid
    # oscillation when two adjacent defenders take turns entering a radius.
    site, ready, assault = x[:,7]>0, x[:,11]>0, x[:,12]>0
    friend, current = x[:,2]>0, x[:,15]>0
    allies, foes = 4*x[:,16], 4*x[:,17]
    distance = x[:,4]
    shortage = (foes-allies).clamp(-2,2)
    defend = friend & assault
    crowded = torch.relu(allies-foes-1)
    opportunity = (foes==0) & (allies<=1)
    priority = 9. + 4.*defend + 1.8*assault - 4.4*distance + 1.6*current
    if formation=="rotate":
        priority += 1.6*opportunity - 1.1*crowded - .35*foes + 1.35*defend
    elif formation=="press":
        priority += .7*shortage - .8*crowded + .7*(foes>0)
    else:
        priority += (1.25 if formation=="guard" else .6)*shortage - .92*crowded
        if role in (1,2,3):
            priority += .6*allies
        else:
            priority += .6*opportunity
    goal = torch.where(site & ready & (~friend | assault),priority.clamp(min=.8),old[:,1])
    return torch.stack((old[:,0],goal),-1)
