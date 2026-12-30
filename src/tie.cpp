/////////////////////////////////////////////////////////////////////////////
// Name:        tie.cpp
// Author:      Rodolfo Zitellini
// Created:     26/06/2012
// Copyright (c) Authors and others. All rights reserved.
/////////////////////////////////////////////////////////////////////////////

#include "tie.h"

//----------------------------------------------------------------------------

#include <cassert>

//----------------------------------------------------------------------------

#include "accid.h"
#include "chord.h"
#include "comparison.h"
#include "doc.h"
#include "dot.h"
#include "elementpart.h"
#include "functor.h"
#include "layer.h"
#include "measure.h"
#include "note.h"
#include "rest.h"
#include "slur.h"
#include "staff.h"
#include "stem.h"
#include "vrv.h"

namespace vrv {

//----------------------------------------------------------------------------
// Tie
//----------------------------------------------------------------------------

static const ClassRegistrar<Tie> s_factory("tie", TIE);

Tie::Tie() : ControlElement(TIE), OffsetSpanningInterface(), TimeSpanningInterface(), AttCurvature(), AttLineRendBase()
{
    this->RegisterInterface(OffsetSpanningInterface::GetAttClasses(), OffsetSpanningInterface::IsInterface());
    this->RegisterInterface(TimeSpanningInterface::GetAttClasses(), TimeSpanningInterface::IsInterface());
    this->RegisterAttClass(ATT_CURVATURE);
    this->RegisterAttClass(ATT_LINERENDBASE);

    this->Reset();
}

Tie::Tie(ClassId classId)
    : ControlElement(classId), OffsetSpanningInterface(), TimeSpanningInterface(), AttCurvature(), AttLineRendBase()
{
    this->RegisterInterface(OffsetSpanningInterface::GetAttClasses(), OffsetSpanningInterface::IsInterface());
    this->RegisterInterface(TimeSpanningInterface::GetAttClasses(), TimeSpanningInterface::IsInterface());
    this->RegisterAttClass(ATT_CURVATURE);
    this->RegisterAttClass(ATT_LINERENDBASE);

    this->Reset();
}

Tie::~Tie() {}

void Tie::Reset()
{
    ControlElement::Reset();
    OffsetSpanningInterface::Reset();
    TimeSpanningInterface::Reset();
    this->ResetCurvature();
    this->ResetLineRendBase();
}

bool Tie::AdjustEnharmonicTies(const Doc *doc, const FloatingCurvePositioner *curve, Point bezier[4],
    const Note *startNote, const Note *endNote, curvature_CURVEDIR drawingCurveDir) const
{
    ListOfConstObjects objects = endNote->FindAllDescendantsByType(ACCID);
    if (objects.empty()) return false;

    int overlap = 0;
    bool discard = false;
    for (const Object *object : objects) {
        overlap = curve->CalcAdjustment(object, discard);
    }
    if (!overlap) return false;

    // adjust overlap with regards to direction
    overlap *= (drawingCurveDir == curvature_CURVEDIR_below) ? -1 : 1;

    const int drawingRadius = startNote->GetDrawingRadius(doc);
    const int drawingUnit = doc->GetDrawingUnit(100);
    // adjust endpoints of curve
    if ((startNote->GetDrawingStemDir() == STEMDIRECTION_up) && (drawingCurveDir == curvature_CURVEDIR_above)) {
        bezier[0].x = startNote->GetDrawingX() + 2 * drawingRadius + drawingUnit / 2;
    }
    else {
        bezier[0].x = startNote->GetDrawingX() + drawingRadius;
    }
    if ((startNote->GetDrawingStemDir() == STEMDIRECTION_down) && (drawingCurveDir == curvature_CURVEDIR_below)) {
        bezier[3].x = endNote->GetDrawingX() - drawingUnit / 2;
    }
    else {
        bezier[3].x = endNote->GetDrawingX() + drawingRadius;
    }

    const int endpointShift = overlap * 0.6;
    if (drawingCurveDir == curvature_CURVEDIR_below) {
        if (startNote->GetDrawingLoc() < endNote->GetDrawingLoc()) {
            bezier[0].y += endpointShift;
            bezier[3].y = bezier[0].y;
        }
        else if (startNote->GetDrawingLoc() > endNote->GetDrawingLoc()) {
            bezier[3].y += endpointShift;
            bezier[0].y = bezier[3].y;
        }
    }
    else if (drawingCurveDir == curvature_CURVEDIR_above) {
        if (startNote->GetDrawingLoc() > endNote->GetDrawingLoc()) {
            bezier[0].y += endpointShift;
            bezier[3].y = bezier[0].y;
        }
        else if (startNote->GetDrawingLoc() < endNote->GetDrawingLoc()) {
            bezier[3].y += endpointShift;
            bezier[0].y = bezier[3].y;
        }
    }

    // adjust control points of the curve
    const int length = bezier[3].x - bezier[0].x;
    bezier[1].x = bezier[0].x + 0.25 * length;
    bezier[1].y += 1.2 * overlap;
    bezier[2].x = bezier[0].x + 0.75 * length;
    bezier[2].y += 1.2 * overlap;

    return true;
}

bool Tie::CalculatePosition(const Doc *doc, const Staff *staff, int x1, int x2, int spanningType, Point bezier[4])
{
    if (!doc || !staff) return false;

    const int staffSize = staff->IsTabGuitar() ? staff->GetDrawingStaffNotationSize() : staff->m_drawingStaffSize;
    const int drawingUnit = doc->GetDrawingUnit(staffSize);
    /************** parent layers **************/

    if ((spanningType != SPANNING_START_END) && (spanningType != SPANNING_START) && (spanningType != SPANNING_END)) {
        //  this make no sense
        LogDebug("Tie across an entire system is not supported");
        return false;
    }

    Note *note1 = dynamic_cast<Note *>(this->GetStart());
    Note *note2 = dynamic_cast<Note *>(this->GetEnd());

    if (!note1 && !note2) {
        // no note, obviously nothing to do...
        // this also means that notes with tstamp events are not supported
        return false;
    }

    bool isOuterChordNote = false;
    LayerElement *durElement = NULL;
    Chord *startParentChord = NULL;
    Chord *endParentChord = NULL;
    Layer *layer1 = NULL;
    if (note1) {
        durElement = note1;
        layer1 = note1->m_crossStaff ? note1->m_crossLayer : vrv_cast<Layer *>(note1->GetFirstAncestor(LAYER));
        startParentChord = note1->IsChordTone();
    }
    if (startParentChord) {
        durElement = startParentChord;
        if (startParentChord->m_crossStaff) layer1 = startParentChord->m_crossLayer;
    }
    if (note2) {
        endParentChord = note2->IsChordTone();
    }

    Point startPoint(x1, staff->GetDrawingY());
    Point endPoint(x2, staff->GetDrawingY());

    /************** note stem direction **************/

    data_STEMDIRECTION noteStemDir = STEMDIRECTION_NONE;
    switch (spanningType) {
        case SPANNING_START_END:
        case SPANNING_START:
        case SPANNING_END: {
            if (note1)
                noteStemDir = note1->GetDrawingStemDir();
            else if (note2)
                noteStemDir = note2->GetDrawingStemDir();
            break;
        }
        default: break;
    }

    /************** direction **************/

    bool isAboveStaffCenter = startPoint.y > (staff->GetDrawingY() - 4 * drawingUnit);
    curvature_CURVEDIR drawingCurveDir
        = this->GetPreferredCurveDirection(layer1, note1, startParentChord, noteStemDir, isAboveStaffCenter);
    if (startParentChord) {
        if (((curvature_CURVEDIR_above == drawingCurveDir) && (note1 == startParentChord->GetTopNote()))
            || ((curvature_CURVEDIR_below == drawingCurveDir) && (note1 == startParentChord->GetBottomNote()))) {
            isOuterChordNote = true;
        }
    }

    /************** x positions **************/

    const bool adjustVertically = this->CalculateXPosition(doc, staff, startParentChord, endParentChord, spanningType,
        isOuterChordNote, startPoint, endPoint, drawingCurveDir);

    /************** y position **************/

    const bool isGraceToNoteTie = (note1 && note2) && note1->IsGraceNote() && !note2->IsGraceNote();

    const int ySign = (drawingCurveDir == curvature_CURVEDIR_above) ? 1 : -1;

    startPoint.y += ySign * drawingUnit / 2;
    endPoint.y += ySign * drawingUnit / 2;
    if (adjustVertically && !isGraceToNoteTie) {
        startPoint.y += ySign * drawingUnit;
        endPoint.y += ySign * drawingUnit;
    }

    /************** bezier points **************/

    // adjust the 'height' of the bezier based on the width of staff lines to make sure that the tie does not overlap
    // with them
    int height = (1.6 - doc->GetOptions()->m_staffLineWidth.GetValue()) * drawingUnit;
    const int distance = endPoint.x - startPoint.x;
    if (staff->IsTabGuitar()) height = std::min(height, std::max(drawingUnit / 2, distance / 2));

    // control points
    Point c1, c2;

    c1.x = startPoint.x + distance / 4; // point at 1/4
    c2.x = startPoint.x + distance / 4 * 3; // point at 3/4

    c1.y = startPoint.y + ySign * height;
    c2.y = endPoint.y + ySign * height;

    // Point bezier[4];
    bezier[0] = startPoint;
    bezier[1] = c1;
    bezier[2] = c2;
    bezier[3] = endPoint;

    assert(this->GetCurrentFloatingPositioner());
    FloatingPositioner *positioner = this->GetCurrentFloatingPositioner();
    assert(positioner && positioner->Is(FLOATING_CURVE_POSITIONER));
    FloatingCurvePositioner *curve = vrv_cast<FloatingCurvePositioner *>(positioner);
    assert(curve);

    const int thickness = drawingUnit * doc->GetOptions()->m_tieMidpointThickness.GetValue();
    curve->UpdateCurveParams(bezier, thickness, drawingCurveDir);

    if ((!startParentChord || isOuterChordNote) && durElement && (spanningType != SPANNING_END)) {
        this->UpdateTiePositioning(curve, bezier, durElement, note1, drawingUnit, drawingCurveDir);
        curve->UpdateCurveParams(bezier, thickness, drawingCurveDir);
    }
    if (!startParentChord && !endParentChord && note1 && note2 && (spanningType == SPANNING_START_END)) {
        if (this->AdjustEnharmonicTies(doc, curve, bezier, note1, note2, drawingCurveDir)) {
            curve->UpdateCurveParams(bezier, thickness, drawingCurveDir);
        }
    }

    return true;
}

int Tie::CalculateXBesideChord(const Doc *doc, bool isStartPoint) const
{
    const Note *startNote = dynamic_cast<const Note *>(this->GetStart());
    const Note *note = isStartPoint ? startNote : dynamic_cast<const Note *>(this->GetEnd());
    const Chord *chord = note ? note->IsChordTone() : NULL;
    if (!startNote || !chord) return VRV_UNSET;
    // The same staff as in View::DrawTimeSpanningElement and Tie::CalculateXPosition
    const Staff *staff = chord->GetAncestorStaff();
    if (isStartPoint) {
        const Measure *measure = vrv_cast<const Measure *>(startNote->GetFirstAncestor(MEASURE));
        const std::vector<const Staff *> staves = this->GetTstampStaves(measure, this);
        if (staves.empty()) return VRV_UNSET;
        staff = staves.front();
    }
    if (!chord->HasAdjacentNotesInStaff(staff)) return VRV_UNSET;

    const Chord *startChord = startNote->IsChordTone();
    const Layer *layer = vrv_cast<const Layer *>(startNote->GetFirstAncestor(LAYER));
    if (startNote->m_crossStaff) layer = startNote->m_crossLayer;
    if (startChord && startChord->m_crossStaff) layer = startChord->m_crossLayer;
    const curvature_CURVEDIR curveDir
        = this->GetPreferredCurveDirection(layer, startNote, startChord, startNote->GetDrawingStemDir(), true);
    const int x = note->GetDrawingX() + note->GetDrawingRadius(doc);
    return this->CalculateAdjacentChordXOffset(doc, staff, chord, note, curveDir, x, isStartPoint);
}

int Tie::CalculateAdjacentChordXOffset(const Doc *doc, const Staff *staff, const Chord *parentChord, const Note *note,
    curvature_CURVEDIR drawingCurveDir, int initialX, bool isStartPoint) const
{
    assert(parentChord);
    const int drawingUnit = doc->GetDrawingUnit(staff->m_drawingStaffSize);
    const int radius = note ? note->GetDrawingRadius(doc) : drawingUnit;

    // adjust starting point for the ties in chords with adjacent notes
    if (isStartPoint) {
        const int defaultX = initialX + (radius + drawingUnit / 2);
        // if stem is down adjacent notes are going to be on the left side of the stem, hence always take right side of
        // the chord
        if (parentChord->GetDrawingStemDir() == STEMDIRECTION_down) {
            if ((curvature_CURVEDIR_below == drawingCurveDir) && (note == parentChord->GetBottomNote())) {
                return defaultX;
            }
            const Stem *stem = parentChord->GetDrawingStem();
            if (stem && !stem->IsVirtual()) {
                return stem->GetContentRight() + 2 * radius + drawingUnit / 2;
            }
            else {
                return parentChord->GetContentRight() + drawingUnit / 2;
            }
        }
        else {
            if (!note) return defaultX;
            const std::list<const Note *> adjacentNotes
                = parentChord->GetAdjacentNotesList(staff, note->GetDrawingLoc());
            for (const auto adjacentNote : adjacentNotes) {
                if (adjacentNote->GetDrawingX() > note->GetDrawingX()) {
                    if ((drawingCurveDir == curvature_CURVEDIR_above)
                        && (note->GetDrawingLoc() < adjacentNote->GetDrawingLoc())) {
                        return parentChord->GetContentRight() + drawingUnit / 2;
                    }
                    else if ((drawingCurveDir == curvature_CURVEDIR_below)
                        && (note->GetDrawingLoc() > adjacentNote->GetDrawingLoc())) {
                        return parentChord->GetContentRight() + drawingUnit / 2;
                    }
                }
            }
            return defaultX;
        }
    }
    // adjust ending point for the ties in chords with adjacent notes
    else {
        const int defaultX = initialX - (radius + drawingUnit / 2);
        // similar to the starting point - when stem direction is up, all adjacent notes are on the right, so take left
        // side of the chord
        if (parentChord->GetDrawingStemDir() == STEMDIRECTION_up) {
            if ((curvature_CURVEDIR_above == drawingCurveDir) && (note == parentChord->GetTopNote())) {
                return defaultX;
            }
            const Stem *stem = parentChord->GetDrawingStem();
            if (stem && !stem->IsVirtual()) {
                return stem->GetContentLeft() - 2 * radius - drawingUnit / 2;
            }
            else {
                return parentChord->GetContentLeft() - drawingUnit / 2;
            }
        }
        else {
            if (!note) return defaultX;
            const std::list<const Note *> adjacentNotes
                = parentChord->GetAdjacentNotesList(staff, note->GetDrawingLoc());
            for (const auto adjacentNote : adjacentNotes) {
                if (adjacentNote->GetDrawingX() < note->GetDrawingX()) {
                    if ((drawingCurveDir == curvature_CURVEDIR_above)
                        && (note->GetDrawingLoc() < adjacentNote->GetDrawingLoc())) {
                        return parentChord->GetContentLeft() - drawingUnit / 2;
                    }
                    else if ((drawingCurveDir == curvature_CURVEDIR_below)
                        && (note->GetDrawingLoc() > adjacentNote->GetDrawingLoc())) {
                        return parentChord->GetContentLeft() - drawingUnit / 2;
                    }
                }
            }
            return defaultX;
        }
    }
}

bool Tie::CalculateXPosition(const Doc *doc, const Staff *staff, const Chord *startParentChord,
    const Chord *endParentChord, int spanningType, bool isOuterChordNote, Point &startPoint, Point &endPoint,
    curvature_CURVEDIR drawingCurveDir) const
{
    const Note *startNote = dynamic_cast<const Note *>(this->GetStart());
    const Note *endNote = dynamic_cast<const Note *>(this->GetEnd());
    const int r1 = startNote ? startNote->GetDrawingRadius(doc) : 0;
    const int r2 = endNote ? endNote->GetDrawingRadius(doc) : 0;

    if (staff->IsTabGuitar()) {
        const int unit = doc->GetDrawingUnit(staff->GetDrawingStaffNotationSize());
        const bool hasStart = startNote && (spanningType != SPANNING_END);
        const bool hasEnd = endNote && (spanningType != SPANNING_START);

        // The connector adds a notehead radius, but fret glyphs are centered on the note position.
        if (hasStart) {
            startPoint.x -= r1;
            startPoint.y = startNote->GetDrawingY();
        }
        if (hasEnd) {
            endPoint.x -= r2;
            endPoint.y = endNote->GetDrawingY();
        }
        if (!hasStart) startPoint.y = endPoint.y;
        if (!hasEnd) endPoint.y = startPoint.y;
        if (spanningType == SPANNING_START)
            endPoint.x -= (unit + doc->GetDrawingBarLineWidth(staff->m_drawingStaffSize)) / 2;

        const int startOffset = (hasStart && startNote->HasSelfHorizontalBB())
            ? startNote->GetSelfRight() - startNote->GetDrawingX() + unit / 4
            : 0;
        const int endOffset = (hasEnd && endNote->HasSelfHorizontalBB())
            ? endNote->GetDrawingX() - endNote->GetSelfLeft() + unit / 4
            : 0;
        if (endPoint.x - startPoint.x > startOffset + endOffset + unit) {
            startPoint.x += startOffset;
            endPoint.x -= endOffset;
        }
        else {
            // For short ties, place the endpoints over the actual fret glyphs instead of phantom noteheads.
            const bool above = (drawingCurveDir == curvature_CURVEDIR_above);
            if (hasStart && startNote->HasSelfVerticalBB())
                startPoint.y = above ? startNote->GetSelfTop() : startNote->GetSelfBottom();
            if (hasEnd && endNote->HasSelfVerticalBB())
                endPoint.y = above ? endNote->GetSelfTop() : endNote->GetSelfBottom();
            if (!hasStart) startPoint.y = endPoint.y;
            if (!hasEnd) endPoint.y = startPoint.y;
        }
        return false;
    }

    // Vertical correction cannot be applied for chords
    const int drawingUnit = doc->GetDrawingUnit(staff->m_drawingStaffSize);
    const double minTieLength = doc->GetOptions()->m_tieMinLength.GetValue();
    const bool isShortTie = (endPoint.x - startPoint.x < (1 + minTieLength) * drawingUnit + r1 + r2);
    const bool adjustVertically = !startParentChord && !endParentChord && isShortTie;

    // the normal case
    if (spanningType == SPANNING_START_END) {
        if (startNote) {
            startPoint.y = startNote->GetDrawingY();
            endPoint.y = startPoint.y;
        }
        else if (endNote) {
            endPoint.y = endNote->GetDrawingY();
            startPoint.y = endPoint.y;
        }
        // isShort is never true with tstamp1
        if (!adjustVertically) {
            // startPoint
            if (startParentChord && startParentChord->HasAdjacentNotesInStaff(staff)) {
                startPoint.x = this->CalculateAdjacentChordXOffset(
                    doc, staff, startParentChord, startNote, drawingCurveDir, startPoint.x, true);
            }
            else {
                startPoint.x += r1 + drawingUnit / 2;
            }
            // endPoint
            const Staff *endStaff = staff;
            if (endParentChord) endStaff = endParentChord->GetAncestorStaff();
            if (endParentChord && endParentChord->HasAdjacentNotesInStaff(endStaff)) {
                endPoint.x = this->CalculateAdjacentChordXOffset(
                    doc, endStaff, endParentChord, endNote, drawingCurveDir, endPoint.x, false);
            }
            else {
                endPoint.x -= r2 + drawingUnit / 2;
            }
        }
        else {
            // Prevent collisions with articulations
            if (startNote && startNote->FindDescendantByType(ARTIC)) {
                startPoint.x += r1;
            }
            if (endNote && endNote->FindDescendantByType(ARTIC)) {
                endPoint.x -= r2;
            }
        }
        // Prevent collisions with dots
        if (startParentChord && !isOuterChordNote && (startParentChord->GetDots() > 0)) {
            if (isShortTie) {
                startPoint.x += drawingUnit;
            }
            else {
                const Dots *dots = vrv_cast<const Dots *>(startParentChord->FindDescendantByType(DOTS));
                assert(dots);
                startPoint.x = dots->GetDrawingX() + (1 + startParentChord->GetDots()) * drawingUnit;
            }
        }
    }
    // This is the case when the tie is split over two system of two pages.
    // In this case, we are now drawing its beginning to the end of the measure (i.e., the last aligner)
    else if (spanningType == SPANNING_START) {
        if (startNote) {
            startPoint.y = startNote->GetDrawingY();
            endPoint.y = startPoint.y;
        }
        if (!adjustVertically) {
            if (startParentChord && startParentChord->HasAdjacentNotesInStaff(staff)) {
                startPoint.x = this->CalculateAdjacentChordXOffset(
                    doc, staff, startParentChord, startNote, drawingCurveDir, startPoint.x, true);
            }
            else {
                startPoint.x += r1 + drawingUnit / 2;
            }
            if (startNote && startNote->GetDots() > 0) {
                startPoint.x += drawingUnit * startNote->GetDots() * 3 / 2;
            }
            else if (startParentChord && (startParentChord->GetDots() > 0)) {
                startPoint.x += 2 * drawingUnit * startParentChord->GetDots();
            }
        }
        else {
            // Prevent collisions with articulations
            if (startNote && startNote->FindDescendantByType(ARTIC)) {
                startPoint.x += r1;
            }
        }
        // Prevent collisions with dots
        if (startParentChord && !isOuterChordNote && (startParentChord->GetDots() > 0)) {
            const Dots *dots = vrv_cast<const Dots *>(startParentChord->FindDescendantByType(DOTS));
            assert(dots);
            startPoint.x = dots->GetDrawingX() + (1 + startParentChord->GetDots()) * drawingUnit;
        }
        endPoint.x -= (drawingUnit + doc->GetDrawingBarLineWidth(staff->m_drawingStaffSize)) / 2;
    }
    // Now this is the case when the tie is split but we are drawing the end of it
    else if (spanningType == SPANNING_END) {
        if (endNote) {
            endPoint.y = endNote->GetDrawingY();
            startPoint.y = endPoint.y;
        }
        if (!adjustVertically) {
            // endPoint
            const Staff *endStaff = staff;
            if (endParentChord) endStaff = endParentChord->GetAncestorStaff();
            if (endParentChord && endParentChord->HasAdjacentNotesInStaff(endStaff)) {
                endPoint.x = this->CalculateAdjacentChordXOffset(
                    doc, endStaff, endParentChord, endNote, drawingCurveDir, endPoint.x, false);
            }
            else {
                endPoint.x -= r2 + drawingUnit / 2;
            }
        }
        else {
            // Prevent collisions with articulations
            if (endNote && endNote->FindDescendantByType(ARTIC)) {
                endPoint.x -= r2;
            }
        }
    }

    return adjustVertically;
}

curvature_CURVEDIR Tie::GetPreferredCurveDirection(const Layer *layer, const Note *note, const Chord *startParentChord,
    data_STEMDIRECTION noteStemDir, bool isAboveStaffCenter) const
{
    data_STEMDIRECTION layerStemDir;
    curvature_CURVEDIR drawingCurveDir = curvature_CURVEDIR_above;
    // first should be the tie @curvedir
    if (this->HasCurvedir()) {
        drawingCurveDir
            = (this->GetCurvedir() == curvature_CURVEDIR_above) ? curvature_CURVEDIR_above : curvature_CURVEDIR_below;
    }
    // then layer direction trumps note direction. It usually comes from the layer number, which doesn't always say
    // which layer is the upper one. So turn the tie if the other side is free and either both its notes have their stem
    // there, or this side has the other layers
    else if (layer && ((layerStemDir = layer->GetDrawingStemDir(note)) != STEMDIRECTION_NONE)) {
        layerStemDir = this->GetLayerSide(note, layerStemDir, true);
        drawingCurveDir = (layerStemDir == STEMDIRECTION_up) ? curvature_CURVEDIR_above : curvature_CURVEDIR_below;
    }
    // look if in a chord
    else if (startParentChord) {
        if (startParentChord->PositionInChord(note) < 0) {
            drawingCurveDir = curvature_CURVEDIR_below;
        }
        else if (startParentChord->PositionInChord(note) > 0) {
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

bool Tie::FacesOtherLayers(const Note *note, data_STEMDIRECTION side) const
{
    const Chord *chord = note->IsChordTone();
    const LayerElement *durElement = chord ? static_cast<const LayerElement *>(chord) : note;
    // Not the layer of the staff that a cross-staff note is drawn on, because that one is another layer
    const Layer *layer = vrv_cast<const Layer *>(note->GetFirstAncestor(LAYER));
    assert(layer);

    bool hasNotesBehind = false;
    bool facesRests = false;
    for (const Object *object : layer->GetLayerElementsForTimeSpanOf(durElement, true)) {
        ListOfConstObjects elements = { object };
        if (object->Is(CHORD)) elements = object->FindAllDescendantsByType(NOTE);
        for (const Object *element : elements) {
            const int distance = vrv_cast<const LayerElement *>(element)->GetDrawingY() - note->GetDrawingY();
            const bool isOnSide = (side == STEMDIRECTION_up) ? (distance > 0) : (distance < 0);
            if (element->Is(NOTE)) {
                if (isOnSide) return true;
                hasNotesBehind = hasNotesBehind || (distance != 0);
            }
            else if (element->IsAnyOf(std::array{ REST, MREST })) {
                facesRests = facesRests || isOnSide;
            }
        }
    }
    // Notes matter more than rests
    return facesRests && !hasNotesBehind;
}

data_STEMDIRECTION Tie::GetLayerSide(const Note *note, data_STEMDIRECTION layerStemDir, bool withTies) const
{
    const Note *endNote = dynamic_cast<const Note *>(this->GetEnd());
    const data_STEMDIRECTION otherDir = (layerStemDir == STEMDIRECTION_up) ? STEMDIRECTION_down : STEMDIRECTION_up;
    if (!note || !endNote || this->FacesOtherLayers(note, otherDir)) return layerStemDir;

    const bool hasOtherStems = (note->GetDrawingStemDir() == otherDir) && (endNote->GetDrawingStemDir() == otherDir);
    if (!hasOtherStems
        && (!this->FacesOtherLayers(note, layerStemDir) || this->FacesOtherLayers(endNote, otherDir))) {
        return layerStemDir;
    }

    if (this->IsSideFree(note, endNote, otherDir, withTies, true)) return otherDir;
    // A tie that only touches a rest is better than one that runs through notes or other things
    const bool isBetter = !this->IsSideFree(note, endNote, layerStemDir, withTies, false)
        && this->IsSideFree(note, endNote, otherDir, withTies, false);
    return isBetter ? otherDir : layerStemDir;
}

data_STEMDIRECTION Tie::GetDefaultSide(const Note *note) const
{
    if (this->HasCurvedir()) {
        return (this->GetCurvedir() == curvature_CURVEDIR_above) ? STEMDIRECTION_up : STEMDIRECTION_down;
    }
    const LayerElement *element = note;
    if (const Chord *chord = note->IsChordTone(); chord && chord->m_crossStaff) element = chord;
    const Layer *layer
        = element->m_crossStaff ? element->m_crossLayer : vrv_cast<const Layer *>(note->GetFirstAncestor(LAYER));
    return layer ? layer->GetDrawingStemDir(note) : STEMDIRECTION_NONE;
}

data_STEMDIRECTION Tie::GetExpectedSide(const Note *note) const
{
    const data_STEMDIRECTION side = this->GetDefaultSide(note);
    if (this->HasCurvedir() || (side == STEMDIRECTION_NONE)) return side;
    return this->GetLayerSide(note, side, false);
}

bool Tie::IsSideFree(
    const Note *startNote, const Note *endNote, data_STEMDIRECTION side, bool withTies, bool withRests) const
{
    const Measure *measure = vrv_cast<const Measure *>(startNote->GetFirstAncestor(MEASURE));
    const Measure *endMeasure = vrv_cast<const Measure *>(endNote->GetFirstAncestor(MEASURE));
    const Object *system = startNote->GetFirstAncestor(SYSTEM);
    const Staff *staff = startNote->GetAncestorStaff(RESOLVE_CROSS_STAFF);
    const Doc *doc = vrv_cast<const Doc *>(this->GetFirstAncestor(DOC));
    if (!measure || !endMeasure || !system || !staff || !doc) return false;
    // The page of the end note may not be laid out yet
    if (!startNote->GetAlignment() || !endNote->GetAlignment()) return false;

    // A tie that is short, or may be because it is split between systems, starts and ends over the note heads
    const bool isSplit = (system != endNote->GetFirstAncestor(SYSTEM));
    const int distance = endNote->GetDrawingX() - startNote->GetDrawingX() - 2 * startNote->GetDrawingRadius(doc);
    const double minDistance = 1.5 + doc->GetOptions()->m_tieMinLength.GetValue();
    const bool isShort = isSplit || (distance < minDistance * doc->GetDrawingUnit(staff->m_drawingStaffSize));

    // The stem of a note on the side that the tie comes from, and the flag of the first note
    const Note *stemNote = (side == STEMDIRECTION_up) ? startNote : endNote;
    if (isShort && (stemNote->GetDrawingStemDir() == side)) return false;
    if (startNote->GetDrawingStemDir() == side) {
        const Chord *chord = startNote->IsChordTone();
        const Object *stemmed = chord ? static_cast<const Object *>(chord) : startNote;
        if (stemmed->FindDescendantByType(FLAG)) return false;
    }

    if (withTies && this->MeetsOtherTies(startNote, endNote, side)) return false;
    if (this->MeetsSlurs(startNote, endNote, side)) return false;

    if (this->MeetsElements(startNote, endNote, side, measure, isShort, withRests)
        || this->MeetsUntimedElements(startNote, endNote, side, measure, withRests)) {
        return false;
    }
    if (measure == endMeasure) return true;

    // Do not look for a better side across whole measures
    const Object *endSystem = endNote->GetFirstAncestor(SYSTEM);
    const Object *next = system->GetNext(measure, MEASURE);
    if ((isSplit && next) || ((isSplit ? endSystem->GetFirst(MEASURE) : next) != endMeasure)) return false;

    return (isSplit || !this->MeetsStaffDefElements(startNote, endMeasure, side))
        && !this->MeetsElements(startNote, endNote, side, endMeasure, isShort, withRests)
        && !this->MeetsUntimedElements(startNote, endNote, side, endMeasure, withRests);
}

bool Tie::IsInTheWay(const Note *note, data_STEMDIRECTION side, double loc1, double loc2)
{
    const int sign = (side == STEMDIRECTION_up) ? 1 : -1;
    const double distance1 = sign * (loc1 - note->GetDrawingLoc());
    const double distance2 = sign * (loc2 - note->GetDrawingLoc());
    return (std::max(distance1, distance2) > 0.5) && (std::min(distance1, distance2) < 2.0);
}

bool Tie::MeetsOtherTies(const Note *startNote, const Note *endNote, data_STEMDIRECTION side) const
{
    const Object *measure = startNote->GetFirstAncestor(MEASURE);
    const Object *endMeasure = endNote->GetFirstAncestor(MEASURE);
    const Fraction startTime = startNote->GetAlignment()->GetTime();
    const Fraction endTime = endNote->GetAlignment()->GetTime();
    const int staffN = startNote->GetAncestorStaff(RESOLVE_CROSS_STAFF)->GetN();

    for (const Object *object : startNote->GetFirstAncestor(SYSTEM)->FindAllDescendantsByType(TIE)) {
        const Tie *tie = vrv_cast<const Tie *>(object);
        const Note *start = dynamic_cast<const Note *>(tie->GetStart());
        const Note *end = dynamic_cast<const Note *>(tie->GetEnd());
        if ((tie == this) || !start || !end || !start->GetAlignment() || !end->GetAlignment()) continue;
        if (start->GetAncestorStaff(RESOLVE_CROSS_STAFF)->GetN() != staffN) continue;

        // Only the ties that sound together with this one
        const Object *firstMeasure = start->GetFirstAncestor(MEASURE);
        const Object *lastMeasure = end->GetFirstAncestor(MEASURE);
        const bool isBefore = (lastMeasure == measure) ? (end->GetAlignment()->GetTime() <= startTime)
                                                       : Object::IsPreOrdered(lastMeasure, measure);
        const bool isAfter = (firstMeasure == endMeasure) ? (start->GetAlignment()->GetTime() >= endTime)
                                                          : Object::IsPreOrdered(endMeasure, firstMeasure);
        if (isBefore || isAfter) continue;

        // Parallel ties of one layer fit closer together than others
        const bool isParallel = (start->GetFirstAncestor(LAYER) == startNote->GetFirstAncestor(LAYER))
            && (start->GetAlignment() == startNote->GetAlignment())
            && (end->GetAlignment() == endNote->GetAlignment());
        const double height = isParallel ? 2.0 : 2.7;
        const int loc = start->GetDrawingLoc();
        const data_STEMDIRECTION defaultSide = tie->GetDefaultSide(start);
        const data_STEMDIRECTION expectedSide = tie->GetExpectedSide(start);
        for (const data_STEMDIRECTION tieSide : { STEMDIRECTION_up, STEMDIRECTION_down }) {
            // The other tie may turn too, or not, and without a side of its layer it may be on either side
            if ((tieSide != defaultSide) && (tieSide != expectedSide) && (defaultSide != STEMDIRECTION_NONE)) continue;
            const int sign = (tieSide == STEMDIRECTION_up) ? 1 : -1;
            if (IsInTheWay(startNote, side, loc, loc + height * sign)) return true;
        }
    }
    return false;
}

bool Tie::MeetsSlurs(const Note *startNote, const Note *endNote, data_STEMDIRECTION side) const
{
    auto isAt = [](const LayerElement *element, const Note *note) {
        return element && (element->GetAlignment() == note->GetAlignment());
    };
    const Measure *measure = vrv_cast<const Measure *>(startNote->GetFirstAncestor(MEASURE));
    const Staff *staff = startNote->GetAncestorStaff(RESOLVE_CROSS_STAFF);
    for (const Object *object : measure->FindAllDescendantsByType(SLUR)) {
        const Slur *slur = vrv_cast<const Slur *>(object);
        const SlurCurveDirection curveDir = slur->GetDrawingCurveDir();
        // Only a slur between the same notes as the tie runs right along it
        if ((curveDir != ((side == STEMDIRECTION_up) ? SlurCurveDirection::Above : SlurCurveDirection::Below))
            || !isAt(slur->GetStart(), startNote) || !isAt(slur->GetEnd(), endNote)) {
            continue;
        }
        if (!slur->GetStart()->Is(TIMESTAMP_ATTR)) {
            if (slur->GetStart()->GetAncestorStaff(RESOLVE_CROSS_STAFF) == staff) return true;
            continue;
        }
        const std::vector<const Staff *> staves = slur->GetTstampStaves(measure, slur);
        if (std::find(staves.begin(), staves.end(), staff) != staves.end()) return true;
    }
    return false;
}

bool Tie::MeetsElements(const Note *startNote, const Note *endNote, data_STEMDIRECTION side, const Measure *measure,
    bool isShort, bool withRests) const
{
    const bool isFirst = (measure == startNote->GetFirstAncestor(MEASURE));
    const bool isLast = (measure == endNote->GetFirstAncestor(MEASURE));
    const Fraction from = isFirst ? startNote->GetAlignment()->GetTime() : Fraction(0);
    // Include what starts together with the end note
    const Fraction to = isLast ? endNote->GetAlignment()->GetTime() + Fraction(1, 1024) : Fraction(1000);
    const Layer *layer = vrv_cast<const Layer *>((isFirst ? startNote : endNote)->GetFirstAncestor(LAYER));
    const Staff *staff = startNote->GetAncestorStaff(RESOLVE_CROSS_STAFF);
    const int radius = startNote->GetDrawingRadius(vrv_cast<const Doc *>(this->GetFirstAncestor(DOC)));

    for (const bool otherLayers : { false, true }) {
        for (const Object *object :
            layer->GetLayerElementsInTimeSpan(from, to - from, measure, staff->GetN(), otherLayers)) {
            const LayerElement *element = vrv_cast<const LayerElement *>(object);
            if (element->Is(REST) && !withRests) continue;
            const Fraction time = element->GetAlignment()->GetTime();
            if (time < from) continue;
            const bool isAtStart = isFirst && (time == from);
            const bool isAtEnd = isLast && (time == endNote->GetAlignment()->GetTime());
            const bool isBetween = !isAtStart && !isAtEnd;
            // What stands above or below the two notes is out of the way, unless it is moved to the side of the tie
            const bool isMoved = (isAtStart && (element->GetDrawingX() > startNote->GetDrawingX() + radius))
                || (isAtEnd && (element->GetDrawingX() < endNote->GetDrawingX() - radius));
            // But its flag reaches after it, and its accidentals before it
            const bool isOwn = (element == startNote) || (element == startNote->IsChordTone());
            const bool withStem = isBetween || (isAtStart && !isOwn && element->FindDescendantByType(FLAG));
            const bool withAccids = isBetween || isAtEnd;
            const bool withHeads = isBetween || isShort || isMoved;
            if (this->MeetsElement(startNote, side, element, withHeads, withAccids, withStem)) return true;
        }
    }
    return false;
}

bool Tie::MeetsUntimedElements(const Note *startNote, const Note *endNote, data_STEMDIRECTION side,
    const Measure *measure, bool withRests) const
{
    const Staff *staff = startNote->GetAncestorStaff(RESOLVE_CROSS_STAFF);
    AttNIntegerComparison isSameStaff(STAFF, staff->GetN());
    const Object *measureStaff = measure->FindDescendantByComparison(&isSameStaff);
    if (!measureStaff) return false;
    const Doc *doc = vrv_cast<const Doc *>(this->GetFirstAncestor(DOC));
    const double unit = doc->GetDrawingUnit(staff->m_drawingStaffSize);

    ListOfConstObjects objects;
    ClassIdsComparison isUntimed({ CLEF, MREST, NOTE });
    measureStaff->FindAllDescendantsByComparison(&objects, &isUntimed);
    for (const Object *object : objects) {
        const LayerElement *element = vrv_cast<const LayerElement *>(object);
        if (element->Is(MREST)) {
            // It stands in the middle of the measure
            const double loc
                = startNote->GetDrawingLoc() + (element->GetDrawingY() - startNote->GetDrawingY()) / unit;
            if (withRests && IsInTheWay(startNote, side, loc - 1.5, loc + 1.5)) return true;
            continue;
        }
        if ((measure == startNote->GetFirstAncestor(MEASURE)) && (element->GetDrawingX() <= startNote->GetDrawingX())) {
            continue;
        }
        if ((measure == endNote->GetFirstAncestor(MEASURE)) && (element->GetDrawingX() >= endNote->GetDrawingX())) {
            continue;
        }
        // The notes after a clef cannot be compared with the ones before it
        if (element->Is(CLEF)) return true;
        if (element->IsGraceNote() && this->MeetsElement(startNote, side, element, true, true, true)) return true;
    }
    return false;
}

bool Tie::MeetsStaffDefElements(const Note *startNote, const Measure *measure, data_STEMDIRECTION side) const
{
    const Staff *staff = startNote->GetAncestorStaff(RESOLVE_CROSS_STAFF);
    AttNIntegerComparison isSameStaff(STAFF, staff->GetN());
    const Object *measureStaff = measure->FindDescendantByComparison(&isSameStaff);
    // Only the first layer has them
    const Layer *layer = measureStaff ? vrv_cast<const Layer *>(measureStaff->FindDescendantByType(LAYER)) : NULL;
    if (!layer) return false;
    const bool hasChange = layer->GetStaffDefClef() || layer->GetStaffDefKeySig() || layer->GetStaffDefMeterSig()
        || layer->GetStaffDefMeterSigGrp();
    return hasChange && IsInTheWay(startNote, side, 0, 2 * (staff->m_drawingLines - 1));
}

bool Tie::MeetsElement(const Note *startNote, data_STEMDIRECTION side, const LayerElement *element, bool withHeads,
    bool withAccids, bool withStem) const
{
    if (element->Is(REST)) {
        const Rest *rest = vrv_cast<const Rest *>(element);
        const double reach = (rest->GetActualDur() > DURATION_2) ? 3.5 : 1.5;
        return withHeads && withStem
            && IsInTheWay(startNote, side, rest->GetDrawingLoc() - reach, rest->GetDrawingLoc() + reach);
    }
    if (!element->IsAnyOf(std::array{ NOTE, CHORD })) return false;

    ListOfConstObjects notes = { element };
    if (element->Is(CHORD)) notes = element->FindAllDescendantsByType(NOTE);
    int low = VRV_UNSET;
    int high = VRV_UNSET;
    for (const Object *object : notes) {
        if ((object == startNote) || (object == this->GetEnd())) continue;
        const Note *note = vrv_cast<const Note *>(object);
        const int loc = note->GetDrawingLoc();
        low = (low == VRV_UNSET) ? loc : std::min(low, loc);
        high = (high == VRV_UNSET) ? loc : std::max(high, loc);
        const Accid *accid = note->GetDrawingAccid();
        if (withHeads && IsInTheWay(startNote, side, loc - 1, loc + 1)) return true;
        if (withAccids && accid && accid->HasAccid() && IsInTheWay(startNote, side, loc - 2.5, loc + 2.5)) return true;
    }
    if (!withStem || (low == VRV_UNSET)) return false;

    const StemmedDrawingInterface *interface = element->GetStemmedDrawingInterface();
    const Stem *stem = interface ? interface->GetDrawingStem() : NULL;
    if (!stem || stem->IsVirtual()) return false;
    const Doc *doc = vrv_cast<const Doc *>(this->GetFirstAncestor(DOC));
    const Staff *staff = startNote->GetAncestorStaff(RESOLVE_CROSS_STAFF);
    // With room for a beam at the end
    const double unit = doc->GetDrawingUnit(staff->m_drawingStaffSize);
    const double length = std::abs(stem->GetDrawingStemLen()) / unit + 1;
    return (stem->GetDrawingStemDir() == STEMDIRECTION_up) ? IsInTheWay(startNote, side, low, low + length)
                                                         : IsInTheWay(startNote, side, high, high - length);
}

void Tie::UpdateTiePositioning(const FloatingCurvePositioner *curve, Point bezier[4], const LayerElement *durElement,
    const Note *startNote, int drawingUnit, curvature_CURVEDIR drawingCurveDir) const
{
    ListOfConstObjects objects;
    ClassIdsComparison cmp({ DOT, DOTS, FLAG });
    durElement->FindAllDescendantsByComparison(&objects, &cmp);

    int adjust = 0;
    int dotsPosition = 0;
    for (const Object *object : objects) {
        if (!object->HasSelfBB()) continue;
        // if we have possible overlap with dots, we need to move tie up/down to avoid it. This happens only for the
        // outer ties, so there should be no issue of inner tie moving up and colliding with other elements
        if (object->Is(DOTS)) {
            bool discard = false;
            // initial margin is non-zero to make sure that we adjust ties that are very close to the dots, but don't
            // overlap with them
            int margin = 25;
            // overlap with elements opposite to direction of the tie; this is needed to make sure there is no overlap
            // with dots BB that is on the curving side of the tie. Ideally this should be changed when each dot in the
            // chord gets separate BB
            int oppositeOverlap = 0;
            // calculate position for the tie in case there is overlap with FLAG in the future
            dotsPosition = object->GetDrawingX()
                + (1 + dynamic_cast<const AttAugmentDots *>(durElement)->GetDots()) * drawingUnit;
            if (durElement->Is(CHORD)) {
                // If this is chord, we need to make sure that ties are compared against relative dot. Since all dots
                // have one BB and this action is done for outer ties only, we can safely take height of the BB to
                // determine margin for adjustment calculation
                const Chord *parentChord = vrv_cast<const Chord *>(durElement);
                int offset = (object->GetSelfRight() - object->GetSelfLeft()) / parentChord->GetDots();
                if ((drawingCurveDir == curvature_CURVEDIR_above) && (startNote != parentChord->GetTopNote())) {
                    margin = object->GetSelfBottom() - object->GetSelfTop() + offset;
                }
                else if ((drawingCurveDir == curvature_CURVEDIR_below) && (startNote != parentChord->GetBottomNote())) {
                    margin = object->GetSelfBottom() - object->GetSelfTop() - offset;
                }
                const int overlap = curve->CalcAdjustment(object, discard);
                if ((overlap > 0) && (overlap < 1.5 * offset)) {
                    oppositeOverlap = overlap;
                }
            }
            // calculate intersection with curve based on margin
            const int step = drawingUnit / 2;
            int intersection = curve->CalcAdjustment(object, discard, margin, false);
            if (intersection) {
                intersection = (intersection / step + 1) * step + 0.5 * step;
                intersection *= (drawingCurveDir == curvature_CURVEDIR_below) ? -1 : 1;
            }
            else if (oppositeOverlap) {
                intersection = (oppositeOverlap / step) * step * 0.5;
            }
            else {
                continue;
            }

            if (std::abs(intersection) > std::abs(adjust)) adjust = intersection;
        }
        // In case there is overlap with flag, we need to move starting point to the side, to avoid it
        else if (object->Is(FLAG)) {
            bool discard = false;
            int intersection = curve->CalcAdjustment(object, discard);
            if (intersection != 0) {
                // in case there is an overlap with flag and dots are present - shift tie starting point to the right of
                // the dot, otherwise shift it just enough to avoid overlapping with flag
                if (!dotsPosition) {
                    bezier[0].x += drawingUnit;
                }
                else {
                    bezier[0].x = dotsPosition;
                }
                const int controlPointDist = (bezier[3].x - bezier[0].x) / 4;
                bezier[1].x = bezier[0].x + controlPointDist;
                bezier[2].x = bezier[3].x - controlPointDist;
            }
        }
    }
    if (adjust) {
        for (int i = 0; i < 4; ++i) {
            bezier[i].y += adjust;
        }
    }
}
//----------------------------------------------------------------------------
// Tie functor methods
//----------------------------------------------------------------------------

FunctorCode Tie::Accept(Functor &functor)
{
    return functor.VisitTie(this);
}

FunctorCode Tie::Accept(ConstFunctor &functor) const
{
    return functor.VisitTie(this);
}

FunctorCode Tie::AcceptEnd(Functor &functor)
{
    return functor.VisitTieEnd(this);
}

FunctorCode Tie::AcceptEnd(ConstFunctor &functor) const
{
    return functor.VisitTieEnd(this);
}

} // namespace vrv
