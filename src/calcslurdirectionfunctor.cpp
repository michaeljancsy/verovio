/////////////////////////////////////////////////////////////////////////////
// Name:        calcslurdirectionfunctor.cpp
// Author:      David Bauer
// Created:     2023
// Copyright (c) Authors and others. All rights reserved.
/////////////////////////////////////////////////////////////////////////////

#include "calcslurdirectionfunctor.h"

//----------------------------------------------------------------------------

#include <algorithm>
#include <array>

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
        slur->SetDrawingCurveDir((dirAwayFromOtherLayers == curvature_CURVEDIR_above) ? SlurCurveDirection::Above
                                                                                      : SlurCurveDirection::Below);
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

    ListOfConstObjects measures{ startMeasure };
    if (startMeasure != endMeasure) {
        measures.clear();
        ClassIdComparison isMeasure(MEASURE);
        FindAllBetweenFunctor findAllBetween(&isMeasure, &measures, startMeasure, endMeasure);
        system->Process(findAllBetween, 1);
    }

    const std::set<int> staffNs = { start->GetAncestorStaff(RESOLVE_CROSS_STAFF)->GetN(),
        end->GetAncestorStaff(RESOLVE_CROSS_STAFF)->GetN() };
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

    const ListOfConstObjects notes = this->CollectVisibleNotes(slur, system);
    auto isInSlurLayer = [start, end](const Note *note) {
        auto isInLayerOf = [note](const LayerElement *element) {
            return (note->GetOriginalLayerN() == element->GetOriginalLayerN())
                && (note->GetAncestorStaff()->GetN() == element->GetAncestorStaff()->GetN());
        };
        return isInLayerOf(start) || isInLayerOf(end);
    };

    // At the start and the end, a note without a stem of its own or with the same stem direction looks like a further
    // note of the same chord
    auto isLikeChordTone = [this, start, end](const Note *note) {
        const data_STEMDIRECTION stemDir = this->GetVisibleStemDir(note);
        const std::array<const LayerElement *, 2> boundaries = { start, end };
        return std::any_of(boundaries.begin(), boundaries.end(), [&](const LayerElement *element) {
            return (element->GetFirstAncestor(MEASURE) == note->GetFirstAncestor(MEASURE))
                && (element->GetAlignment()->GetTime() == note->GetAlignment()->GetTime())
                && (element->GetAncestorStaff(RESOLVE_CROSS_STAFF) == note->GetAncestorStaff(RESOLVE_CROSS_STAFF))
                && ((stemDir == STEMDIRECTION_NONE) || (stemDir == this->GetVisibleStemDir(element)));
        });
    };
    auto getDuration = [](const Note *note) {
        const Chord *chord = note->IsChordTone();
        return chord ? chord->GetAlignmentDuration() : note->GetAlignmentDuration();
    };
    auto soundsWithSlurLayer = [&](const Note *note) {
        const Fraction time = note->GetAlignment()->GetTime();
        return std::any_of(notes.begin(), notes.end(), [&](const Object *object) {
            const Note *other = vrv_cast<const Note *>(object);
            if (!isInSlurLayer(other)) return false;
            if (other->GetFirstAncestor(MEASURE) != note->GetFirstAncestor(MEASURE)) return false;
            const Fraction otherTime = other->GetAlignment()->GetTime();
            return (time < otherTime + getDuration(other)) && (otherTime < time + getDuration(note));
        });
    };

    // The stem of a note that both layers share shows on which side the other layer is, its pitch doesn't
    auto isUnison = [&](const Note *note) {
        return std::any_of(notes.begin(), notes.end(), [&](const Object *object) {
            const Note *other = vrv_cast<const Note *>(object);
            return isInSlurLayer(other) && (other->GetDiatonicPitch() == note->GetDiatonicPitch())
                && (other->GetFirstAncestor(MEASURE) == note->GetFirstAncestor(MEASURE))
                && (other->GetAlignment()->GetTime() == note->GetAlignment()->GetTime());
        });
    };

    // Compare the pitches of the layer of the slur with those of the other layers
    std::vector<int> slurPitches, otherPitches;
    bool hasOtherAbove = false;
    bool hasOtherBelow = false;
    for (const Object *object : notes) {
        const Note *note = vrv_cast<const Note *>(object);
        if (isInSlurLayer(note)) {
            slurPitches.push_back(note->GetDiatonicPitch());
        }
        else if (!isLikeChordTone(note) && soundsWithSlurLayer(note)) {
            const data_STEMDIRECTION stemDir = isUnison(note) ? this->GetVisibleStemDir(note) : STEMDIRECTION_NONE;
            if (stemDir == STEMDIRECTION_down) {
                hasOtherBelow = true;
            }
            else if (stemDir == STEMDIRECTION_up) {
                hasOtherAbove = true;
            }
            else {
                otherPitches.push_back(note->GetDiatonicPitch());
            }
        }
    }
    if (slurPitches.empty()) return curvature_CURVEDIR_NONE;
    const auto [slurMin, slurMax] = std::minmax_element(slurPitches.begin(), slurPitches.end());
    // The layers can share the outermost pitch of the slur, but not all pitches
    if (!otherPitches.empty()) {
        const auto [otherMin, otherMax] = std::minmax_element(otherPitches.begin(), otherPitches.end());
        const bool areAbove = (*otherMin >= *slurMax) && (*otherMax > *slurMin);
        const bool areBelow = (*otherMax <= *slurMin) && (*otherMin < *slurMax);
        if (!areAbove && !areBelow) return curvature_CURVEDIR_NONE;
        hasOtherAbove = hasOtherAbove || areAbove;
        hasOtherBelow = hasOtherBelow || areBelow;
    }
    if (hasOtherAbove && !hasOtherBelow) return curvature_CURVEDIR_below;
    if (hasOtherBelow && !hasOtherAbove) return curvature_CURVEDIR_above;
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
