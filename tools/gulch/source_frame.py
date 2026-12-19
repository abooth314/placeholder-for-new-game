"""Numeric source-to-native authoring fit, independent of runtime geometry.

Source X increases north and source Y west. Native W increases west and N
follows the flag axis. A north-up paper view uses (-W, N). Physical distances
and movement remain native hyperboloid operations.
"""
from __future__ import annotations
import math

FLAG_A = (1540.423, 1481.325)
FLAG_H = (916.0226, 1434.405)
SOURCE_SPAN = math.dist(FLAG_A, FLAG_H)
NORTH_AXIS = tuple((a-b)/SOURCE_SPAN for a,b in zip(FLAG_A,FLAG_H))
ORIGIN = tuple((a+b)*.5 for a,b in zip(FLAG_A,FLAG_H))
WEST_SCALE = .9144
NORTH_SCALE = 566.28/SOURCE_SPAN
HEIGHT_DATUM = 300.


def to_chart(x, y, z=None):
    dx,dy=x-ORIGIN[0],y-ORIGIN[1]
    nx,ny=NORTH_AXIS
    w=WEST_SCALE*(dy*nx-dx*ny)
    n=NORTH_SCALE*(dx*nx+dy*ny)
    return (w,n) if z is None else (w,n,(z-HEIGHT_DATUM)*WEST_SCALE)


def to_source(w, n, height=None):
    nx,ny=NORTH_AXIS
    a=n/NORTH_SCALE;b=w/WEST_SCALE
    x=ORIGIN[0]+a*nx-b*ny
    y=ORIGIN[1]+a*ny+b*nx
    return (x,y) if height is None else (x,y,HEIGHT_DATUM+height/WEST_SCALE)


def heading(adt_y_degrees, west, curvature=256.):
    nx,ny=NORTH_AXIS;angle=math.radians(adt_y_degrees)
    dw=WEST_SCALE*(ny*math.cos(angle)-nx*math.sin(angle))
    dn=NORTH_SCALE*(-nx*math.cos(angle)-ny*math.sin(angle))
    return math.atan2(dw,math.cosh(west/curvature)*dn)


def parameters():
    nx,ny=NORTH_AXIS
    return dict(source_axes=['X north','Y west','Z up'],native_axes=['W west','N flag axis','normal height'],
                source_flag_anchors=[FLAG_A,FLAG_H],source_origin=ORIGIN,
                matrix_source_xy_to_wn=[[-WEST_SCALE*ny,WEST_SCALE*nx],[NORTH_SCALE*nx,NORTH_SCALE*ny]],
                source_unit_to_metres=WEST_SCALE,north_chart_scale=NORTH_SCALE,
                height_datum_source_units=HEIGHT_DATUM,
                geographic_north_from_flag_axis_deg=math.degrees(math.atan2(-WEST_SCALE*ny,NORTH_SCALE*nx)),
                qualification='Fermi coordinates are authoring parameters; distances, routes and collisions use native hyperboloid points.')
