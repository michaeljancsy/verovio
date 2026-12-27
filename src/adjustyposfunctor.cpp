/////////////////////////////////////////////////////////////////////////////
// Name:        adjustyposfunctor.cpp
// Author:      David Bauer
// Created:     2023
// Copyright (c) Authors and others. All rights reserved.
/////////////////////////////////////////////////////////////////////////////

#include "adjustyposfunctor.h"

//----------------------------------------------------------------------------

#include "beam.h"
#include "beamspan.h"
#include "calcalignmentpitchposfunctor.h"
#include "calcstemfunctor.h"
#include "cursor.h"
#include "div.h"
#include "doc.h"
#include "elementpart.h"
#include "layer.h"
#include "staff.h"
#include "stem.h"
#include "system.h"
#include "tuplet.h"

//----------------------------------------------------------------------------

namespace vrv {

//----------------------------------------------------------------------------
// AdjustYPosFunctor
//----------------------------------------------------------------------------

AdjustYPosFunctor::AdjustYPosFunctor(Doc *doc) : DocFunctor(doc)
{
    m_cumulatedShift = 0;
}

FunctorCode AdjustYPosFunctor::VisitDiv(Div *div)
{
    div->AdjustRunningElementYPos();

    return FUNCTOR_SIBLINGS;
}

FunctorCode AdjustYPosFunctor::VisitStaffAlignment(StaffAlignment *staffAlignment)
{
    const int defaultSpacing = staffAlignment->GetMinimumSpacing(m_doc);
    int minSpacing = staffAlignment->CalcMinimumRequiredSpacing(m_doc);
    minSpacing = std::max(staffAlignment->GetRequestedSpacing(), minSpacing);

    if (minSpacing > defaultSpacing) {
        m_cumulatedShift += minSpacing - defaultSpacing;
    }

    staffAlignment->SetYRel(staffAlignment->GetYRel() - m_cumulatedShift);

    return FUNCTOR_CONTINUE;
}

FunctorCode AdjustYPosFunctor::VisitSystem(System *system)
{
    // We need to call this explicitly because changing the YRel of the StaffAligner (below in the functor)
    // will not trigger it
    system->ResetCachedDrawingY();

    m_cumulatedShift = 0;

    system->m_systemAligner.Process(*this);

    return FUNCTOR_CONTINUE;
}

//----------------------------------------------------------------------------
// AdjustCrossStaffYPosFunctor
//----------------------------------------------------------------------------

AdjustCrossStaffYPosFunctor::AdjustCrossStaffYPosFunctor(Doc *doc) : DocFunctor(doc) {}

FunctorCode AdjustCrossStaffYPosFunctor::VisitChord(Chord *chord)
{
    if (!chord->HasCrossStaff()) return FUNCTOR_SIBLINGS;

    // For cross staff chords we need to re-calculate the stem because the staff position might have changed
    CalcAlignmentPitchPosFunctor calcAlignmentPitchPos(m_doc);
    chord->Process(calcAlignmentPitchPos);

    CalcStemFunctor calcStem(m_doc);
    chord->Process(calcStem);

    return FUNCTOR_SIBLINGS;
}

FunctorCode AdjustCrossStaffYPosFunctor::VisitSystem(System *system)
{
    ArrayOfObjects *drawingList = system->GetDrawingList();
    for (auto &item : *drawingList) {
        if (item->Is(BEAMSPAN)) {
            // Here we could check that the beamSpan is actually cross-staff. Otherwise doing this is pointless
            BeamSpan *beamSpan = vrv_cast<BeamSpan *>(item);
            assert(beamSpan);
            BeamSpanSegment *segment = beamSpan->GetSegmentForSystem(system);
            if (segment) {
                segment->CalcBeam(segment->GetLayer(), segment->GetStaff(), m_doc, beamSpan, beamSpan->m_drawingPlace);
                this->MoveTupletsOffBeam(beamSpan, segment);
            }
        }
    }

    return FUNCTOR_CONTINUE;
}

void AdjustCrossStaffYPosFunctor::MoveTupletsOffBeam(const BeamSpan *beamSpan, const BeamSpanSegment *segment) const
{
    const int unit = m_doc->GetDrawingUnit(segment->GetStaff()->m_drawingStaffSize);

    // How far each tuplet has to move for its bracket and number to clear the beam
    std::map<Tuplet *, int> shifts;
    for (const BeamElementCoord *coord : segment->m_beamElementCoordRefs) {
        Tuplet *tuplet = vrv_cast<Tuplet *>(coord->m_element->GetFirstAncestor(TUPLET));
        if (!tuplet || !coord->m_stem) continue;

        const bool isStemUp = (coord->m_stem->GetDrawingStemDir() == STEMDIRECTION_up);
        if (tuplet->GetDrawingBracketPos() != (isStemUp ? STAFFREL_basic_above : STAFFREL_basic_below)) continue;

        const TupletBracket *bracket = vrv_cast<const TupletBracket *>(tuplet->GetFirst(TUPLET_BRACKET));
        const TupletNum *num = vrv_cast<const TupletNum *>(tuplet->GetFirst(TUPLET_NUM));
        int y = 0;
        if (bracket && (bracket->GetDrawingXRight() > bracket->GetDrawingXLeft())) {
            const double slope = double(bracket->GetDrawingYRight() - bracket->GetDrawingYLeft())
                / (bracket->GetDrawingXRight() - bracket->GetDrawingXLeft());
            y = bracket->GetDrawingYLeft() + slope * (coord->m_x - bracket->GetDrawingXLeft());
        }
        else if (num) {
            y = num->GetDrawingY();
        }
        else {
            continue;
        }

        int margin = 2 * unit;
        // The additional beams of a mixed beam can be on the side of the tuplet
        if (coord->m_partialFlagPlace == (isStemUp ? BEAMPLACE_above : BEAMPLACE_below)) {
            margin += (coord->m_dur - DURATION_8) * beamSpan->m_beamWidth + beamSpan->m_beamWidthBlack;
        }
        const int sign = isStemUp ? 1 : -1;
        const int shift = margin - sign * (y - coord->m_yBeam);
        if (shift > std::abs(shifts[tuplet])) shifts[tuplet] = sign * shift;
    }

    for (const auto &[tuplet, shift] : shifts) {
        for (ClassId classId : { TUPLET_BRACKET, TUPLET_NUM }) {
            LayerElement *part = vrv_cast<LayerElement *>(tuplet->GetFirst(classId));
            if (part) part->SetDrawingYRel(part->GetDrawingYRel() + shift);
        }
    }
}

FunctorCode AdjustCrossStaffYPosFunctor::VisitTupletEnd(Tuplet *tuplet)
{
    // The numbers and brackets of nested tuplets would need to be kept clear of each other
    if (tuplet->GetFirstAncestor(TUPLET) || tuplet->FindDescendantByType(TUPLET)) return FUNCTOR_CONTINUE;

    TupletBracket *bracket = vrv_cast<TupletBracket *>(tuplet->GetFirst(TUPLET_BRACKET));
    TupletNum *num = vrv_cast<TupletNum *>(tuplet->GetFirst(TUPLET_NUM));
    Beam *numBeam = tuplet->GetNumAlignedBeam();
    Beam *bracketBeam = tuplet->GetBracketAlignedBeam();

    // A number in a bracket follows the bracket
    if (num && num->HasSelfBB() && !num->GetAlignedBracket() && numBeam
        && (numBeam->m_drawingPlace == BEAMPLACE_mixed)) {
        this->CalcMixedBeam(numBeam);
        const BeamSegment &segment = numBeam->m_beamSegment;
        const int x = num->GetDrawingXMid(m_doc);
        const int width = num->GetSelfRight() - num->GetSelfLeft();
        const data_STAFFREL_basic side = tuplet->HasNumPlace()
            ? tuplet->GetNumPlace()
            : this->GetFreeSide(numBeam, x, width, tuplet->GetDrawingNumPos());
        const int beamY = segment.GetStartingY() + segment.m_beamSlope * (x - segment.GetStartingX());
        const int y
            = beamY + this->CalcOffsetFromBeam(tuplet, numBeam, segment, side, x - width / 2, x + width / 2);
        num->SetDrawingYRel(num->GetDrawingYRel() + y - num->GetDrawingY());
    }

    // Brackets with rests keep the position that is clear of the rests
    if (bracket && bracket->HasSelfBB() && bracketBeam && (bracketBeam->m_drawingPlace == BEAMPLACE_mixed)
        && !tuplet->FindDescendantByType(REST)) {
        this->CalcMixedBeam(bracketBeam);
        // The position of the bracket is relative to the beam
        bracket->SetDrawingYRel(this->CalcOffsetFromBeam(tuplet, bracketBeam, bracketBeam->m_beamSegment,
            tuplet->GetDrawingBracketPos(), bracket->GetDrawingXLeft(), bracket->GetDrawingXRight()));
        bracket->SetDrawingYRelLeft(0);
        bracket->SetDrawingYRelRight(0);
    }

    return FUNCTOR_CONTINUE;
}

void AdjustCrossStaffYPosFunctor::CalcMixedBeam(Beam *beam) const
{
    // Same as when drawing the beam. The staff position might have changed
    beam->m_beamSegment.InitCoordRefs(beam->GetElementCoords());
    Layer *layer = vrv_cast<Layer *>(beam->GetFirstAncestor(LAYER));
    beam->m_beamSegment.CalcBeam(layer, beam->m_beamStaff, m_doc, beam, beam->GetPlace());
}

int AdjustCrossStaffYPosFunctor::CalcOffsetFromBeam(const Tuplet *tuplet, const BeamDrawingInterface *beam,
    const BeamSegment &segment, data_STAFFREL_basic side, int left, int right) const
{
    const bool isAbove = (side == STAFFREL_basic_above);
    const data_BEAMPLACE flagSide = isAbove ? BEAMPLACE_above : BEAMPLACE_below;
    const int margin = 2 * m_doc->GetDrawingUnit(beam->m_beamStaff->m_drawingStaffSize);

    int offset = margin;
    // The y position of a mixed beam is its top
    if (!isAbove && (beam->m_drawingPlace == BEAMPLACE_mixed)) offset += beam->m_beamWidthBlack;

    // The additional beams can be on the same side
    int additionalBeams = 0;
    for (const BeamElementCoord *coord : segment.m_beamElementCoordRefs) {
        if ((coord->m_partialFlagPlace == flagSide) && (coord->m_element->GetFirstAncestor(TUPLET) == tuplet)) {
            additionalBeams = std::max(additionalBeams, coord->m_dur - DURATION_8);
        }
    }
    offset += additionalBeams * beam->m_beamWidth;

    // Articulations can be there too
    for (const Object *artic : tuplet->FindAllDescendantsByType(ARTIC)) {
        if (!artic->HasSelfBB() || (artic->GetSelfRight() < left) || (artic->GetSelfLeft() > right)) continue;
        const int articX = (artic->GetSelfLeft() + artic->GetSelfRight()) / 2;
        const int beamY = segment.GetStartingY() + segment.m_beamSlope * (articX - segment.GetStartingX());
        const int height = isAbove ? artic->GetSelfTop() - beamY : beamY - artic->GetSelfBottom();
        offset = std::max(offset, height + margin);
    }

    return isAbove ? offset : -offset;
}

data_STAFFREL_basic AdjustCrossStaffYPosFunctor::GetFreeSide(
    const Beam *beam, int x, int width, data_STAFFREL_basic preferredSide) const
{
    bool isAboveFree = true;
    bool isBelowFree = true;
    for (const BeamElementCoord *coord : beam->m_beamSegment.m_beamElementCoordRefs) {
        const LayerElement *element = coord->m_element;
        bool isAbove = false;
        if (coord->m_stem) {
            if (std::abs(coord->m_x - x) > width) continue;
            isAbove = (coord->m_stem->GetDrawingStemDir() == STEMDIRECTION_down);
        }
        else if (element->Is(REST) && element->HasSelfBB()) {
            if ((element->GetSelfLeft() > x + width) || (element->GetSelfRight() < x - width)) continue;
            isAbove = (element->GetDrawingY() > coord->m_yBeam);
        }
        else {
            continue;
        }
        (isAbove ? isAboveFree : isBelowFree) = false;
    }
    if (isAboveFree == isBelowFree) return preferredSide;
    return isAboveFree ? STAFFREL_basic_above : STAFFREL_basic_below;
}

} // namespace vrv
