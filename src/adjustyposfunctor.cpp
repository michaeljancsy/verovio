/////////////////////////////////////////////////////////////////////////////
// Name:        adjustyposfunctor.cpp
// Author:      David Bauer
// Created:     2023
// Copyright (c) Authors and others. All rights reserved.
/////////////////////////////////////////////////////////////////////////////

#include "adjustyposfunctor.h"

//----------------------------------------------------------------------------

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

} // namespace vrv
