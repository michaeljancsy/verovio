/////////////////////////////////////////////////////////////////////////////
// Name:        tie.h
// Author:      Rodolfo Zitellini
// Created:     26/06/2012
// Copyright (c) Authors and others. All rights reserved.
/////////////////////////////////////////////////////////////////////////////

#ifndef __VRV_TIE_H__
#define __VRV_TIE_H__

#include "controlelement.h"
#include "offsetinterface.h"
#include "timeinterface.h"

namespace vrv {

class Chord;
class Layer;
class LayerElement;
class Measure;
class Note;

//----------------------------------------------------------------------------
// Tie
//----------------------------------------------------------------------------

/**
 * This class models the MEI <tie> element.
 */
class Tie : public ControlElement,
            public OffsetSpanningInterface,
            public TimeSpanningInterface,
            public AttCurvature,
            public AttLineRendBase {
public:
    /**
     * @name Constructors, destructors, and other standard methods
     * Reset method resets all attribute classes
     */
    ///@{
    Tie();
    Tie(ClassId classId);
    virtual ~Tie();
    Object *Clone() const override { return new Tie(*this); }
    void Reset() override;
    std::string GetClassName() const override { return "tie"; }
    ///@}

    /**
     * @name Getter to interfaces
     */
    ///@{
    OffsetSpanningInterface *GetOffsetSpanningInterface() override { return vrv_cast<OffsetSpanningInterface *>(this); }
    const OffsetSpanningInterface *GetOffsetSpanningInterface() const override
    {
        return vrv_cast<const OffsetSpanningInterface *>(this);
    }
    TimePointInterface *GetTimePointInterface() override { return vrv_cast<TimePointInterface *>(this); }
    const TimePointInterface *GetTimePointInterface() const override
    {
        return vrv_cast<const TimePointInterface *>(this);
    }
    TimeSpanningInterface *GetTimeSpanningInterface() override { return vrv_cast<TimeSpanningInterface *>(this); }
    const TimeSpanningInterface *GetTimeSpanningInterface() const override
    {
        return vrv_cast<const TimeSpanningInterface *>(this);
    }
    ///@}

    virtual bool CalculatePosition(
        const Doc *doc, const Staff *staff, int x1, int x2, int spanningType, Point bezier[4]);

    /**
     * Calculate starting/ending point for the ties in the chords with adjacent notes
     */
    int CalculateAdjacentChordXOffset(const Doc *doc, const Staff *staff, const Chord *parentChord, const Note *note,
        curvature_CURVEDIR drawingCurveDir, int initialX, bool isStartPoint) const;

    /**
     * The starting/ending point of the tie if it is in a chord with adjacent notes, or VRV_UNSET
     */
    int CalculateXBesideChord(const Doc *doc, bool isStartPoint) const;

    //----------//
    // Functors //
    //----------//

    /**
     * Interface for class functor visitation
     */
    ///@{
    FunctorCode Accept(Functor &functor) override;
    FunctorCode Accept(ConstFunctor &functor) const override;
    FunctorCode AcceptEnd(Functor &functor) override;
    FunctorCode AcceptEnd(ConstFunctor &functor) const override;
    ///@}

private:
    // Update tie positioning based overlaps with accidentals in cases with enharmonic ties
    bool AdjustEnharmonicTies(const Doc *doc, const FloatingCurvePositioner *curve, Point bezier[4],
        const Note *startNote, const Note *endNote, curvature_CURVEDIR drawingCurveDir) const;

    // Calculate the initial X position and return true if the tie endpoints should be adjusted vertically
    bool CalculateXPosition(const Doc *doc, const Staff *staff, const Chord *startParentChord,
        const Chord *endParentChord, int spanningType, bool isOuterChordNote, Point &startPoint, Point &endPoint,
        curvature_CURVEDIR drawingCurveDir) const;

    // Helper function to get preferred curve direction based on the number of conditions (like note direction, position
    // on the staff, etc.)
    curvature_CURVEDIR GetPreferredCurveDirection(const Layer *layer, const Note *note, const Chord *startParentChord,
        data_STEMDIRECTION noteStemDir, bool isAboveStaffCenter) const;

    // Whether other layers have notes on this side of the note while it sounds, or only rests and no notes behind it
    bool FacesOtherLayers(const Note *note, data_STEMDIRECTION side) const;

    // The side of the layer, or the other one if that is better and nothing is in the way there
    data_STEMDIRECTION GetLayerSide(const Note *note, data_STEMDIRECTION layerStemDir, bool withTies) const;

    // The side that the tie curves to if nothing is in the way there
    data_STEMDIRECTION GetDefaultSide(const Note *note) const;
    data_STEMDIRECTION GetExpectedSide(const Note *note) const;

    // Whether nothing is in the way of a tie between the two notes on this side of them
    bool IsSideFree(
        const Note *startNote, const Note *endNote, data_STEMDIRECTION side, bool withTies, bool withRests) const;

    // Whether something between the two staff locations is in the way of a tie on this side of the note
    static bool IsInTheWay(const Note *note, data_STEMDIRECTION side, double loc1, double loc2);

    // Whether a tie on this side would meet other ties, slurs, elements of the measure, or one element
    bool MeetsOtherTies(const Note *startNote, const Note *endNote, data_STEMDIRECTION side) const;
    bool MeetsSlurs(const Note *startNote, const Note *endNote, data_STEMDIRECTION side) const;
    bool MeetsElements(const Note *startNote, const Note *endNote, data_STEMDIRECTION side, const Measure *measure,
        bool isShort, bool withRests) const;
    // The same for clefs, rests of the whole measure and grace notes, which are not found by their time
    bool MeetsUntimedElements(const Note *startNote, const Note *endNote, data_STEMDIRECTION side,
        const Measure *measure, bool withRests) const;
    // The same for a change of clef, key or time signature at the start of the measure
    bool MeetsStaffDefElements(const Note *startNote, const Measure *measure, data_STEMDIRECTION side) const;
    bool MeetsElement(const Note *startNote, data_STEMDIRECTION side, const LayerElement *element, bool withHeads,
        bool withAccids, bool withStem) const;

    // Update tie positioning based on the overlaps with possible layerElements such as dots/flags
    void UpdateTiePositioning(const FloatingCurvePositioner *curve, Point bezier[4], const LayerElement *durElement,
        const Note *startNote, int height, curvature_CURVEDIR drawingCurveDir) const;

public:
    //
private:
};

} // namespace vrv

#endif
