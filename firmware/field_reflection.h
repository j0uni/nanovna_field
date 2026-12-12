// SPDX-License-Identifier: GPL-3.0-or-later
// S11 portion of ttrftech NanoVNA apply_error_term_at.
// Copyright (c) 2016-2017 TAKAHASHI Tomohiro (TTRFTECH) edy555@gmail.com
#ifndef FIELD_REFLECTION_H
#define FIELD_REFLECTION_H
static inline void field_correct_s11(float v[2], const float ed[2],
                                     const float es[2], const float er[2])
{
    // S11m' = S11m - Ed
    // S11a = S11m' / (Er + Es S11m')
    float s11mr = v[0] - ed[0];
    float s11mi = v[1] - ed[1];
    float err = er[0] + s11mr * es[0] - s11mi * es[1];
    float eri = er[1] + s11mr * es[1] + s11mi * es[0];
    float sq = err*err + eri*eri;
    float s11ar = (s11mr * err + s11mi * eri) / sq;
    float s11ai = (s11mi * err - s11mr * eri) / sq;
    v[0] = s11ar;
    v[1] = s11ai;
}
#endif
