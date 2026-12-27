/////////////////////////////////////////////////////////////////////////////
// Name:        adjustyposfunctor.h
// Author:      David Bauer
// Created:     2023
// Copyright (c) Authors and others. All rights reserved.
/////////////////////////////////////////////////////////////////////////////

#ifndef __VRV_ADJUSTYPOSFUNCTOR_H__
#define __VRV_ADJUSTYPOSFUNCTOR_H__

#include "functor.h"

namespace vrv {

//----------------------------------------------------------------------------
// AdjustYPosFunctor
//----------------------------------------------------------------------------

/**
 * This class adjusts the position of the StaffAlignment.
 */
class AdjustYPosFunctor : public DocFunctor {
public:
    /**
     * @name Constructors, destructors
     */
    ///@{
    AdjustYPosFunctor(Doc *doc);
    virtual ~AdjustYPosFunctor() = default;
    ///@}

    /*
     * Abstract base implementation
     */
    bool ImplementsEndInterface() const override { return false; }

    /*
     * Functor interface
     */
    ///@{
    FunctorCode VisitDiv(Div *div) override;
    FunctorCode VisitStaffAlignment(StaffAlignment *staffAlignment) override;
    FunctorCode VisitSystem(System *system) override;
    ///@}

protected:
    //
private:
    //
public:
    //
private:
    // The cumulated shift
    int m_cumulatedShift;
};

//----------------------------------------------------------------------------
// AdjustCrossStaffYPosFunctor
//----------------------------------------------------------------------------

/**
 * This class adjusts the position of cross-staff elements after the adjustment of the staves.
 */
class AdjustCrossStaffYPosFunctor : public DocFunctor {
public:
    /**
     * @name Constructors, destructors
     */
    ///@{
    AdjustCrossStaffYPosFunctor(Doc *doc);
    virtual ~AdjustCrossStaffYPosFunctor() = default;
    ///@}

    /*
     * Abstract base implementation
     */
    bool ImplementsEndInterface() const override { return true; }

    /*
     * Functor interface
     */
    ///@{
    FunctorCode VisitChord(Chord *chord) override;
    FunctorCode VisitSystem(System *system) override;
    FunctorCode VisitTupletEnd(Tuplet *tuplet) override;
    ///@}

protected:
    //
private:
    // Move the tuplet numbers and brackets that the beam comes too close to when the staves are moved
    void MoveTupletsOffBeam(const BeamSpan *beamSpan, const BeamSpanSegment *segment) const;
    // Calculate a beam between the staves again when these have been moved
    void CalcMixedBeam(Beam *beam) const;
    // The distance from the beam that a tuplet number or bracket from left to right needs on this side of it
    int CalcOffsetFromBeam(const Tuplet *tuplet, const BeamDrawingInterface *beam, const BeamSegment &segment,
        data_STAFFREL_basic side, int left, int right) const;
    // The side of a mixed beam where a tuplet number at x is clear of stems and rests
    data_STAFFREL_basic GetFreeSide(
        const Beam *beam, int x, int width, data_STAFFREL_basic preferredSide) const;

public:
    //
private:
    //
};

} // namespace vrv

#endif // __VRV_ADJUSTYPOSFUNCTOR_H__
