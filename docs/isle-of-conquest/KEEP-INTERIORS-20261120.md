# Keep interiors, 2026-11-20

The northern Horde headquarters remains `saltwake:cinder_works`, with the
instanced `saltwake:horde_drum_panel`; the southern Alliance headquarters
remains `saltwake:pearl_works`. Both keep assemblies also use
`saltwake:wall_stairs`. Their surveyed placements, faction assignments, gate
states and pre-existing accessibility adaptations are unchanged.

The Horde entry uses broader studded iron uprights, timber braces and distinct
wooden treads on the two lower approaches and central return. The circular upper
hall receives a heavier iron wall belt. These are procedural interpretations of
the lower entrance and upper hall in the retained 2009 footage
`D:/Battleground Research/Isle of Conquest/evidence/frames/fine-detail-20261120/horde-035.jpg`,
`horde-040.jpg` and `horde-050.jpg`, and the untextured model 307449 atlas.

The Alliance entry, side halls, switchbacks, lower rooms and war room gain cut
stone framing, joists and timber bracing. Its stair flights and the shared outer
wall stairs now show individual stone treads. Model 307597's group and portal
inventory and the retained Alliance courtyard views inform the broad arrangement
and materials; the trim, timber details and colors are approximations, not
extracted geometry or textures. See `D:/Battleground Research/Isle of Conquest/docs/models/307597.md`,
`D:/Battleground Research/Isle of Conquest/evidence/atlas/build-12.1.5.70783-models/307597.png`, and
`D:/Battleground Research/Isle of Conquest/evidence/frames/fine-detail-20261120/alliance-120.jpg`.

The existing small solid riser boxes remain in place as collision-only parts,
and the independent continuous ramp surfaces still own walking support. The
new larger treads and architectural details are non-solid presentation. Because
the visible stair tops follow the midpoint of each physical ramp interval,
they differ from its continuous surface by up to approximately **0.078 m** on
the headquarters stairs and **0.075 m** on the unscaled shared wall stairs.
An independent comparison against the retained pre-pass runtime found every
solid part, support surface, route point, interior volume and light unchanged
for these four recipes. Fresh native frames of the lower Horde stairs and the
Alliance side stairs were inspected; both Alliance switchbacks, both Horde lower
stair approaches and their return flights passed native possessed-body round
trips. The second Horde approach also passed a routed-movement check. The visual
tread/smooth-support difference remains an explicit limitation, and physical
controller behavior has not been tested.
