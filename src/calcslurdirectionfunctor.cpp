/////////////////////////////////////////////////////////////////////////////
// Name:        calcslurdirectionfunctor.cpp
// Author:      David Bauer
// Created:     2023
// Copyright (c) Authors and others. All rights reserved.
/////////////////////////////////////////////////////////////////////////////

#include "calcslurdirectionfunctor.h"

//----------------------------------------------------------------------------

#include <algorithm>

//----------------------------------------------------------------------------

#include "chord.h"
#include "doc.h"
#include "findfunctor.h"
#include "layer.h"
#include "measure.h"
#include "note.h"
#include "slur.h"
#include "staff.h"
#include "system.h"
#include "vrv.h"

//----------------------------------------------------------------------------

namespace vrv {

//----------------------------------------------------------------------------
// CalcSlurDirectionFunctor
//----------------------------------------------------------------------------

CalcSlurDirectionFunctor::CalcSlurDirectionFunctor(Doc *doc) : DocFunctor(doc) {}

FunctorCode CalcSlurDirectionFunctor::VisitLayerElement(LayerElement *layerElement)
{
    return FUNCTOR_SIBLINGS;
}

FunctorCode CalcSlurDirectionFunctor::VisitSlur(Slur *slur)
{
    // If curve direction is prescribed as above or below, use it
    if (slur->HasCurvedir() && (slur->GetCurvedir() != curvature_CURVEDIR_mixed)) {
        slur->SetDrawingCurveDir(
            (slur->GetCurvedir() == curvature_CURVEDIR_above) ? SlurCurveDirection::Above : SlurCurveDirection::Below);
    }
    if (slur->HasDrawingCurveDir()) return FUNCTOR_CONTINUE;

    // Retrieve boundary
    LayerElement *start = slur->GetStart();
    LayerElement *end = slur->GetEnd();
    if (!start || !end) {
        slur->SetDrawingCurveDir(SlurCurveDirection::Above);
        return FUNCTOR_CONTINUE;
    }

    // If curve direction is prescribed as mixed, use it if boundary lies in different staves
    if (slur->GetCurvedir() == curvature_CURVEDIR_mixed) {
        if (slur->HasBulge()) {
            LogWarning("Mixed curve direction is ignored for slurs with prescribed bulge.");
        }
        else if (start->Is(TIMESTAMP_ATTR) || end->Is(TIMESTAMP_ATTR)) {
            LogWarning("Mixed curve direction is ignored for slurs with tstamp boundary.");
        }
        else {
            const int startStaffN = start->GetAncestorStaff(RESOLVE_CROSS_STAFF)->GetN();
            const int endStaffN = end->GetAncestorStaff(RESOLVE_CROSS_STAFF)->GetN();
            if (startStaffN < endStaffN) {
                slur->SetDrawingCurveDir(SlurCurveDirection::BelowAbove);
                return FUNCTOR_CONTINUE;
            }
            else if (startStaffN > endStaffN) {
                slur->SetDrawingCurveDir(SlurCurveDirection::AboveBelow);
                return FUNCTOR_CONTINUE;
            }
            else {
                LogWarning("Mixed curve direction is ignored for slurs starting and ending on the same staff.");
            }
        }
    }

    // Retrieve staves and system
    std::vector<Staff *> staffList = slur->GetTstampStaves(slur->GetStartMeasure(), slur);
    if (staffList.empty()) {
        slur->SetDrawingCurveDir(SlurCurveDirection::Above);
        return FUNCTOR_CONTINUE;
    }
    Staff *staff = staffList.at(0);
    System *system = vrv_cast<System *>(staff->GetFirstAncestor(SYSTEM));
    assert(system);

    const bool isCrossStaff = (slur->GetBoundaryCrossStaff() != NULL);
    const bool isGraceToNoteSlur
        = !start->Is(TIMESTAMP_ATTR) && !end->Is(TIMESTAMP_ATTR) && start->IsGraceNote() && !end->IsGraceNote();

    const curvature_CURVEDIR dirAwayFromOtherLayers
        = isGraceToNoteSlur ? curvature_CURVEDIR_NONE : this->GetCurveDirectionAwayFromOtherLayers(slur, system);

    if (dirAwayFromOtherLayers != curvature_CURVEDIR_NONE) {
        const bool isAbove = (dirAwayFromOtherLayers == curvature_CURVEDIR_above);
        const int startStaffN = start->GetAncestorStaff(RESOLVE_CROSS_STAFF)->GetN();
        const int endStaffN = end->GetAncestorStaff(RESOLVE_CROSS_STAFF)->GetN();
        // Pass between the staves instead of going around the music of the staff where the slur ends
        if (isAbove && (endStaffN < startStaffN) && !slur->HasBulge()) {
            slur->SetDrawingCurveDir(SlurCurveDirection::AboveBelow);
        }
        else if (!isAbove && (endStaffN > startStaffN) && !slur->HasBulge()) {
            slur->SetDrawingCurveDir(SlurCurveDirection::BelowAbove);
        }
        else {
            slur->SetDrawingCurveDir(isAbove ? SlurCurveDirection::Above : SlurCurveDirection::Below);
        }
    }
    else if (!start->Is(TIMESTAMP_ATTR) && !end->Is(TIMESTAMP_ATTR) && !isGraceToNoteSlur
        && system->HasMixedDrawingStemDir(start, end)) {
        // Handle mixed stem direction
        if (isCrossStaff && (system->GetPreferredCurveDirection(start, end, slur) == curvature_CURVEDIR_below)) {
            slur->SetDrawingCurveDir(SlurCurveDirection::Below);
        }
        else {
            slur->SetDrawingCurveDir(SlurCurveDirection::Above);
        }
    }
    else {
        // Handle uniform stem direction, time stamp boundaries and grace note slurs
        StemmedDrawingInterface *startStemDrawInterface = start->GetStemmedDrawingInterface();
        data_STEMDIRECTION startStemDir = STEMDIRECTION_NONE;
        if (startStemDrawInterface) {
            startStemDir = startStemDrawInterface->GetDrawingStemDir();
        }

        const int center = staff->GetDrawingY() - m_doc->GetDrawingStaffSize(staff->m_drawingStaffSize) / 2;
        const bool isAboveStaffCenter = (start->GetDrawingY() > center);
        if (this->GetPreferredCurveDirection(slur, startStemDir, isAboveStaffCenter, isGraceToNoteSlur)
            == curvature_CURVEDIR_below) {
            slur->SetDrawingCurveDir(SlurCurveDirection::Below);
        }
        else {
            slur->SetDrawingCurveDir(SlurCurveDirection::Above);
        }
    }

    return FUNCTOR_CONTINUE;
}

ListOfConstObjects CalcSlurDirectionFunctor::CollectVisibleNotes(const Slur *slur, const System *system) const
{
    const LayerElement *start = slur->GetStart();
    const LayerElement *end = slur->GetEnd();
    const Object *startMeasure = slur->GetStartMeasure();
    const Object *endMeasure = slur->GetEndMeasure();

    ListOfConstObjects measures;
    ClassIdComparison isMeasure(MEASURE);
    FindAllBetweenFunctor findAllBetween(&isMeasure, &measures, startMeasure, endMeasure);
    system->Process(findAllBetween, 1);

    const std::set<int> staffNs
        = { start->GetAncestorStaff(RESOLVE_CROSS_STAFF)->GetN(), end->GetAncestorStaff(RESOLVE_CROSS_STAFF)->GetN() };
    ListOfConstObjects notes;
    for (const Object *measure : measures) {
        for (const Object *object : measure->FindAllDescendantsByType(NOTE, false)) {
            const Note *note = vrv_cast<const Note *>(object);
            if (!note->GetAlignment() || !note->IsVisible()) continue;
            if (!staffNs.contains(note->GetAncestorStaff(RESOLVE_CROSS_STAFF)->GetN())) continue;
            const Fraction time = note->GetAlignment()->GetTime();
            if ((measure == startMeasure) && (time < start->GetAlignment()->GetTime())) continue;
            if ((measure == endMeasure) && (time > end->GetAlignment()->GetTime())) continue;
            notes.push_back(note);
        }
    }
    return notes;
}

data_STEMDIRECTION CalcSlurDirectionFunctor::GetVisibleStemDir(const LayerElement *element) const
{
    if (const Chord *chord = element->Is(NOTE) ? vrv_cast<const Note *>(element)->IsChordTone() : NULL) {
        element = chord;
    }
    // Whole and longer notes have a stem direction, but no stem
    const DurationInterface *duration = element->GetDurationInterface();
    if (duration && (duration->GetNoteOrChordDur(element) < DURATION_2)) return STEMDIRECTION_NONE;
    const StemmedDrawingInterface *interface = element->GetStemmedDrawingInterface();
    return interface ? interface->GetDrawingStemDir() : STEMDIRECTION_NONE;
}

curvature_CURVEDIR CalcSlurDirectionFunctor::GetCurveDirectionAwayFromOtherLayers(
    const Slur *slur, const System *system) const
{
    const LayerElement *start = slur->GetStart();
    const LayerElement *end = slur->GetEnd();
    if (start->Is(TIMESTAMP_ATTR) || end->Is(TIMESTAMP_ATTR)) return curvature_CURVEDIR_NONE;
    if (!start->GetAlignment() || !end->GetAlignment()) return curvature_CURVEDIR_NONE;
    // Open slurs can end on a barline, which has no staff
    if (!start->GetAncestorStaff(RESOLVE_CROSS_STAFF, false)) return curvature_CURVEDIR_NONE;
    if (!end->GetAncestorStaff(RESOLVE_CROSS_STAFF, false)) return curvature_CURVEDIR_NONE;

    // With another layer at the start of the slur, the direction of its layer decides
    const auto [layer, layerElement] = slur->GetBoundaryLayer();
    if (!layer || (layer->GetDrawingStemDir(layerElement) != STEMDIRECTION_NONE)) return curvature_CURVEDIR_NONE;

    auto isInSlurLayer = [start, end](const Note *note) {
        auto isInLayerOf = [note](const LayerElement *element) {
            return (note->GetOriginalLayerN() == element->GetOriginalLayerN())
                && (note->GetAncestorStaff()->GetN() == element->GetAncestorStaff()->GetN());
        };
        return isInLayerOf(start) || isInLayerOf(end);
    };
    std::vector<const Note *> slurNotes, otherNotes;
    for (const Object *object : this->CollectVisibleNotes(slur, system)) {
        const Note *note = vrv_cast<const Note *>(object);
        (isInSlurLayer(note) ? slurNotes : otherNotes).push_back(note);
    }

    // At the end, a note without a stem of its own or with the same stem direction looks like a further note of the
    // same chord
    auto isLikeChordTone = [this, end](const Note *note) {
        const data_STEMDIRECTION stemDir = this->GetVisibleStemDir(note);
        return (end->GetFirstAncestor(MEASURE) == note->GetFirstAncestor(MEASURE))
            && (end->GetAlignment()->GetTime() == note->GetAlignment()->GetTime())
            && (end->GetAncestorStaff(RESOLVE_CROSS_STAFF) == note->GetAncestorStaff(RESOLVE_CROSS_STAFF))
            && ((stemDir == STEMDIRECTION_NONE) || (stemDir == this->GetVisibleStemDir(end)));
    };
    auto getDuration = [](const Note *note) {
        const Chord *chord = note->IsChordTone();
        return chord ? chord->GetAlignmentDuration() : note->GetAlignmentDuration();
    };
    auto soundTogether = [&](const Note *note1, const Note *note2) {
        if (note1->GetFirstAncestor(MEASURE) != note2->GetFirstAncestor(MEASURE)) return false;
        const Fraction time1 = note1->GetAlignment()->GetTime();
        const Fraction time2 = note2->GetAlignment()->GetTime();
        return (time1 < time2 + getDuration(note2)) && (time2 < time1 + getDuration(note1));
    };

    // 1 if the note is above the other one, -1 if it is below. The pitch of a note that both layers share doesn't show
    // on which side its layer is, but its stem does
    auto getSide = [this](const Note *note, const Note *other) {
        const int staffN = note->GetAncestorStaff(RESOLVE_CROSS_STAFF)->GetN();
        const int otherStaffN = other->GetAncestorStaff(RESOLVE_CROSS_STAFF)->GetN();
        if (staffN != otherStaffN) return (staffN < otherStaffN) ? 1 : -1;
        const int interval = note->GetDiatonicPitch() - other->GetDiatonicPitch();
        if (interval != 0) return (interval > 0) ? 1 : -1;
        const data_STEMDIRECTION stemDir = this->GetVisibleStemDir(note);
        return (stemDir == STEMDIRECTION_NONE) ? 0 : (stemDir == STEMDIRECTION_up) ? 1 : -1;
    };

    bool hasOtherAbove = false;
    bool hasOtherBelow = false;
    for (const Note *other : otherNotes) {
        if (isLikeChordTone(other)) continue;
        for (const Note *note : slurNotes) {
            if (!soundTogether(note, other)) continue;
            const int side = getSide(other, note);
            hasOtherAbove = hasOtherAbove || (side > 0);
            hasOtherBelow = hasOtherBelow || (side < 0);
            if (hasOtherAbove && hasOtherBelow) return curvature_CURVEDIR_NONE;
        }
    }
    if (hasOtherAbove) return curvature_CURVEDIR_below;
    if (hasOtherBelow) return curvature_CURVEDIR_above;
    return curvature_CURVEDIR_NONE;
}

curvature_CURVEDIR CalcSlurDirectionFunctor::GetGraceCurveDirection(const Slur *slur) const
{
    // Start on the notehead side
    const LayerElement *start = slur->GetStart();
    const StemmedDrawingInterface *startStemDrawInterface = start->GetStemmedDrawingInterface();
    const bool isStemDown
        = startStemDrawInterface && (startStemDrawInterface->GetDrawingStemDir() == STEMDIRECTION_down);
    return isStemDown ? curvature_CURVEDIR_above : curvature_CURVEDIR_below;
}

curvature_CURVEDIR CalcSlurDirectionFunctor::GetPreferredCurveDirection(
    const Slur *slur, data_STEMDIRECTION noteStemDir, bool isAboveStaffCenter, bool isGraceToNoteSlur) const
{
    const Note *startNote = NULL;
    const Chord *startParentChord = NULL;
    if (slur->GetStart()->Is(NOTE)) {
        startNote = vrv_cast<const Note *>(slur->GetStart());
        assert(startNote);
        startParentChord = startNote->IsChordTone();
    }

    const Layer *layer = NULL;
    const LayerElement *layerElement = NULL;
    std::tie(layer, layerElement) = slur->GetBoundaryLayer();
    data_STEMDIRECTION layerStemDir = STEMDIRECTION_NONE;

    curvature_CURVEDIR drawingCurveDir = curvature_CURVEDIR_above;
    // first should be the slur @curvedir
    if (slur->HasCurvedir()) {
        drawingCurveDir
            = (slur->GetCurvedir() == curvature_CURVEDIR_above) ? curvature_CURVEDIR_above : curvature_CURVEDIR_below;
    }
    // grace note slurs in case we have no drawing stem direction on the layer
    else if (isGraceToNoteSlur && layer && layerElement
        && (layer->GetDrawingStemDir(layerElement) == STEMDIRECTION_NONE)) {
        drawingCurveDir = this->GetGraceCurveDirection(slur);
    }
    // otherwise layer direction trumps note direction
    else if (layer && layerElement && ((layerStemDir = layer->GetDrawingStemDir(layerElement)) != STEMDIRECTION_NONE)) {
        drawingCurveDir = (layerStemDir == STEMDIRECTION_up) ? curvature_CURVEDIR_above : curvature_CURVEDIR_below;
    }
    // look if in a chord
    else if (startParentChord) {
        if (startParentChord->PositionInChord(startNote) < 0) {
            drawingCurveDir = curvature_CURVEDIR_below;
        }
        else if (startParentChord->PositionInChord(startNote) > 0) {
            drawingCurveDir = curvature_CURVEDIR_above;
        }
        // away from the stem if odd number (center note)
        else {
            drawingCurveDir = (noteStemDir != STEMDIRECTION_up) ? curvature_CURVEDIR_above : curvature_CURVEDIR_below;
        }
    }
    else if (noteStemDir == STEMDIRECTION_up) {
        drawingCurveDir = curvature_CURVEDIR_below;
    }
    else if (noteStemDir == STEMDIRECTION_NONE) {
        // no information from the note stem directions, look at the position in the notes
        drawingCurveDir = isAboveStaffCenter ? curvature_CURVEDIR_above : curvature_CURVEDIR_below;
    }

    return drawingCurveDir;
}

} // namespace vrv
