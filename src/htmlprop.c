
/*
 * htmlprop.c ---
 *
 *     This file implements the mapping between HTML attributes and CSS
 *     properties.
 *
 *--------------------------------------------------------------------------
 * Copyright (c) 2005 Eolas Technologies Inc.
 * All rights reserved.
 *
 * This Open Source project was made possible through the financial support
 * of Eolas Technologies Inc.
 * 
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are met:
 * 
 *     * Redistributions of source code must retain the above copyright
 *       notice, this list of conditions and the following disclaimer.
 *     * Redistributions in binary form must reproduce the above copyright
 *       notice, this list of conditions and the following disclaimer in the
 *       documentation and/or other materials provided with the distribution.
 *     * Neither the name of the <ORGANIZATION> nor the names of its
 *       contributors may be used to endorse or promote products derived from
 *       this software without specific prior written permission.
 * 
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
 * ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT OWNER OR CONTRIBUTORS BE
 * LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
 * POSSIBILITY OF SUCH DAMAGE.
 */
static const char rcsid[] = "$Id: htmlprop.c,v 1.135 2007/12/05 10:11:12 danielk1977 Exp $";

#include "html.h"
#include <assert.h>
#include <string.h>
#include <stdlib.h>
#include <ctype.h>

/* #define ACCEPT_UNITLESS_LENGTHS */

#define LOG if (p->pTree->options.logcmd && p->pNode)

/*
 * The properties table. This data structure describes the way in
 * which each individual property should be handled in the following
 * use cases:
 *
 *     HtmlNodeGetProperty()       - Format property value as string
 *     HtmlNodeProperties()        - Format property value as string
 *
 *     HtmlComputedValuesCompare() - Compare property values and determine if
 *                                   relayout or repainting is required by the
 *                                   changes.
 *     HtmlComputedValuesInit()    - Initialise property value.
 *
 *     HtmlComputedValuesRelease() - Delete ref to property value.
 *     HtmlComputedValuesSet()     - Set property value.
 */

enum PropertyValueType {
    ENUM, COLOR, LENGTH, IMAGE, BORDERWIDTH, COUNTERLIST, CUSTOM, AUTOINTEGER
};

typedef struct PropertyDef PropertyDef;
struct PropertyDef {
    enum PropertyValueType eType;
    int eProp;
    int iOffset;
    HtmlPropMask mask;
    int iDefault;              /* For LENGTH and BORDERWIDTH */

    int setsizemask;           /* If eType==LENGTH, mask for SetSize() */
    int (*xSet)(HtmlComputedValuesCreator *, CssProperty *);
    Tcl_Obj *(*xObj)(HtmlComputedValues *);
    int isInherit;             /* True to inherit by default */
    int isNolayout;            /* Can be changed without relayout */
};

#define PROPDEF(w, x, y) {                                   \
  w, CSS_PROPERTY_ ## x, offsetof(HtmlComputedValues, y), 0 \
}
#define PROPDEFM(w, x, y, z) {                              \
  w, CSS_PROPERTY_ ## x, offsetof(HtmlComputedValues, y),  \
  PROP_MASK_ ## x, z                                        \
}

static PropertyDef propdef[] = {
  PROPDEF(ENUM, BACKGROUND_ATTACHMENT, eBackgroundAttachment),
  PROPDEF(ENUM, BACKGROUND_REPEAT,     eBackgroundRepeat),
  PROPDEF(ENUM, BOX_SIZING,            eBoxSizing),
  PROPDEF(ENUM, BORDER_BOTTOM_STYLE,   eBorderBottomStyle),
  PROPDEF(ENUM, BORDER_LEFT_STYLE,     eBorderLeftStyle),
  PROPDEF(ENUM, BORDER_RIGHT_STYLE,    eBorderRightStyle),
  PROPDEF(ENUM, BORDER_TOP_STYLE,      eBorderTopStyle),
  PROPDEF(ENUM, CLEAR,                 eClear), 
  PROPDEF(ENUM, CURSOR,                eCursor),
  PROPDEF(ENUM, DISPLAY,               eDisplay), 
  PROPDEF(ENUM, FLOAT,                 eFloat), 
  PROPDEF(ENUM, LIST_STYLE_POSITION,   eListStylePosition),
  PROPDEF(ENUM, LIST_STYLE_TYPE,       eListStyleType),
  PROPDEF(ENUM, OUTLINE_STYLE,         eOutlineStyle),
  PROPDEF(ENUM, OVERFLOW_X,            eOverflowX),
  PROPDEF(ENUM, OVERFLOW_Y,            eOverflowY),
  PROPDEF(ENUM, POSITION,              ePosition),
  PROPDEF(ENUM, TEXT_ALIGN,            eTextAlign), 
  PROPDEF(ENUM, TEXT_DECORATION,       eTextDecoration), 
  PROPDEF(ENUM, WHITE_SPACE,           eWhitespace), 
  PROPDEF(ENUM, BORDER_COLLAPSE,       eBorderCollapse),
  PROPDEF(ENUM, DIRECTION,             eDirection),
  PROPDEF(ENUM, CAPTION_SIDE,          eCaptionSide),
  PROPDEF(ENUM, EMPTY_CELLS,           eEmptyCells),
  PROPDEF(ENUM, FONT_VARIANT,          eFontVariant),
  PROPDEF(ENUM, TABLE_LAYOUT,          eTableLayout),
  PROPDEF(ENUM, TEXT_TRANSFORM,        eTextTransform),
  PROPDEF(ENUM, UNICODE_BIDI,          eUnicodeBidi),
  PROPDEF(ENUM, VISIBILITY,            eVisibility),
  PROPDEF(ENUM, FLEX_DIRECTION,        eFlexDirection),
  PROPDEF(ENUM, FLEX_WRAP,             eFlexWrap),
  PROPDEF(ENUM, JUSTIFY_CONTENT,       eJustifyContent),
  PROPDEF(ENUM, ALIGN_ITEMS,           eAlignItems),
  PROPDEF(ENUM, ALIGN_SELF,            eAlignSelf),
  PROPDEF(ENUM, ALIGN_CONTENT,         eAlignContent),

  /* Note: The CSS2 property 'border-spacing' can be set to
   * either a single or pair of length values. Only a single
   * value is supported at the moment, which is enough to support
   * the html 4.01 cellspacing attribute.
   */
  /* The radii use the BORDERWIDTH type: pixel lengths only, no mask
   * bit required. em/ex radii are rejected (the declaration falls
   * back), % is not supported. The mask is 64-bit now, so upgrading
   * these to LENGTH is possible if %/em radii are ever wanted.
   */
  PROPDEF(BORDERWIDTH, BORDER_TOP_LEFT_RADIUS,     iBorderTopLeftRadius),
  PROPDEF(BORDERWIDTH, BORDER_TOP_RIGHT_RADIUS,    iBorderTopRightRadius),
  PROPDEF(BORDERWIDTH, BORDER_BOTTOM_RIGHT_RADIUS, iBorderBottomRightRadius),
  PROPDEF(BORDERWIDTH, BORDER_BOTTOM_LEFT_RADIUS,  iBorderBottomLeftRadius),
  PROPDEFM(LENGTH, BORDER_SPACING,        iBorderSpacing,    0),
  PROPDEFM(LENGTH, BACKGROUND_POSITION_X, iBackgroundPositionX, 0),
  PROPDEFM(LENGTH, BACKGROUND_POSITION_Y, iBackgroundPositionY, 0),
  PROPDEFM(LENGTH, BOTTOM,                position.iBottom,  PIXELVAL_AUTO),
  PROPDEFM(LENGTH, HEIGHT,                iHeight,           PIXELVAL_AUTO),
  PROPDEFM(LENGTH, LEFT,                  position.iLeft,    PIXELVAL_AUTO),
  PROPDEFM(LENGTH, MARGIN_BOTTOM,         margin.iBottom,    0),
  PROPDEFM(LENGTH, MARGIN_LEFT,           margin.iLeft,      0),
  PROPDEFM(LENGTH, MARGIN_RIGHT,          margin.iRight,     0),
  PROPDEFM(LENGTH, MARGIN_TOP,            margin.iTop,       0),
  PROPDEFM(LENGTH, MAX_HEIGHT,            iMaxHeight,        PIXELVAL_NONE),
  PROPDEFM(LENGTH, MAX_WIDTH,             iMaxWidth,         PIXELVAL_NONE),
  PROPDEFM(LENGTH, MIN_HEIGHT,            iMinHeight,        PIXELVAL_AUTO),
  PROPDEFM(LENGTH, MIN_WIDTH,             iMinWidth,         PIXELVAL_AUTO),
  PROPDEFM(LENGTH, PADDING_BOTTOM,        padding.iBottom,   0),
  PROPDEFM(LENGTH, PADDING_LEFT,          padding.iLeft,     0),
  PROPDEFM(LENGTH, PADDING_RIGHT,         padding.iRight,    0),
  PROPDEFM(LENGTH, PADDING_TOP,           padding.iTop,      0),
  PROPDEFM(LENGTH, RIGHT,                 position.iRight,   PIXELVAL_AUTO),
  PROPDEFM(LENGTH, TEXT_INDENT,           iTextIndent,       0),
  PROPDEFM(LENGTH, TOP,                   position.iTop,     PIXELVAL_AUTO),
  PROPDEFM(LENGTH, WIDTH,                 iWidth,            PIXELVAL_AUTO),
  PROPDEFM(LENGTH, WORD_SPACING,          iWordSpacing,      PIXELVAL_NORMAL),
  PROPDEFM(LENGTH, LETTER_SPACING,        iLetterSpacing,    PIXELVAL_NORMAL),
  PROPDEFM(LENGTH, FLEX_BASIS,            iFlexBasis,        PIXELVAL_AUTO),
  PROPDEFM(LENGTH, ROW_GAP,               iRowGap,           0),
  PROPDEFM(LENGTH, COLUMN_GAP,            iColumnGap,        0),

  PROPDEF(COLOR, BACKGROUND_COLOR,        cBackgroundColor),
  PROPDEF(COLOR, COLOR,                   cColor),
  PROPDEF(COLOR, BORDER_TOP_COLOR,        cBorderTopColor),
  PROPDEF(COLOR, BORDER_RIGHT_COLOR,      cBorderRightColor),
  PROPDEF(COLOR, BORDER_LEFT_COLOR,       cBorderLeftColor),
  PROPDEF(COLOR, BORDER_BOTTOM_COLOR,     cBorderBottomColor),
  PROPDEF(COLOR, OUTLINE_COLOR,           cOutlineColor),

  PROPDEF(IMAGE, _TKHTML_REPLACEMENT_IMAGE, imReplacementImage),
  PROPDEF(IMAGE, BACKGROUND_IMAGE,          imBackgroundImage),
  PROPDEF(IMAGE, LIST_STYLE_IMAGE,          imListStyleImage),

  PROPDEFM(BORDERWIDTH, BORDER_TOP_WIDTH,    border.iTop,    2),
  PROPDEFM(BORDERWIDTH, BORDER_LEFT_WIDTH,   border.iLeft,   2),
  PROPDEFM(BORDERWIDTH, BORDER_RIGHT_WIDTH,  border.iRight,  2),
  PROPDEFM(BORDERWIDTH, BORDER_BOTTOM_WIDTH, border.iBottom, 2),
  PROPDEFM(BORDERWIDTH, OUTLINE_WIDTH,       iOutlineWidth,  2),

  PROPDEF(AUTOINTEGER, Z_INDEX,                    iZIndex),
  PROPDEF(AUTOINTEGER, _TKHTML_ORDERED_LIST_START, iOrderedListStart),
  PROPDEF(AUTOINTEGER, _TKHTML_ORDERED_LIST_VALUE, iOrderedListValue),

  PROPDEF(CUSTOM, VERTICAL_ALIGN,            iVerticalAlign),
  PROPDEF(CUSTOM, LINE_HEIGHT,               iLineHeight),
  PROPDEF(CUSTOM, FLEX_GROW,                 iFlexGrow),
  PROPDEF(CUSTOM, FLEX_SHRINK,               iFlexShrink),
  PROPDEF(CUSTOM, ORDER,                     iOrder),
  PROPDEF(CUSTOM, BOX_SHADOW,                iBoxShadowX),
  PROPDEF(CUSTOM, BACKGROUND_SIZE,           iBackgroundSizeX),
  PROPDEF(CUSTOM, GRID_TEMPLATE_COLUMNS,     pGridColumns),
  PROPDEF(CUSTOM, GRID_TEMPLATE_ROWS,        pGridRows),
  PROPDEF(CUSTOM, GRID_COLUMN_START,         iGridColumnStart),
  PROPDEF(CUSTOM, GRID_COLUMN_END,           iGridColumnEnd),
  PROPDEF(CUSTOM, GRID_ROW_START,            iGridRowStart),
  PROPDEF(CUSTOM, GRID_ROW_END,              iGridRowEnd),

  PROPDEF(CUSTOM, FONT_SIZE,                 fFont),
  PROPDEF(CUSTOM, FONT_WEIGHT,               fFont),
  PROPDEF(CUSTOM, FONT_FAMILY,               fFont),
  PROPDEF(CUSTOM, FONT_STYLE,                fFont),

  PROPDEF(CUSTOM, CONTENT,                   fFont),

  PROPDEF(COUNTERLIST, COUNTER_INCREMENT,    clCounterIncrement),
  PROPDEF(COUNTERLIST, COUNTER_RESET,        clCounterReset),
};

#define SZ_AUTO     0x00000001
#define SZ_INHERIT  0x00000002
#define SZ_NONE     0x00000004
#define SZ_PERCENT  0x00000008
#define SZ_NEGATIVE 0x00000010
#define SZ_NORMAL   0x00000020

#define SZMASKDEF(x, y) { CSS_PROPERTY_ ## x, y }
struct SizemaskDef {
  int eProp;
  int mask;
} sizemskdef[] = {
  SZMASKDEF(BORDER_SPACING,        0),
  SZMASKDEF(BACKGROUND_POSITION_X, SZ_INHERIT|SZ_PERCENT|SZ_NEGATIVE),
  SZMASKDEF(BACKGROUND_POSITION_Y, SZ_INHERIT|SZ_PERCENT|SZ_NEGATIVE),
  SZMASKDEF(BOTTOM,                SZ_INHERIT|SZ_PERCENT|SZ_AUTO|SZ_NEGATIVE),
  SZMASKDEF(HEIGHT,                SZ_INHERIT|SZ_PERCENT|SZ_AUTO),
  SZMASKDEF(LEFT,                  SZ_INHERIT|SZ_PERCENT|SZ_AUTO|SZ_NEGATIVE),
  SZMASKDEF(MARGIN_BOTTOM,         SZ_INHERIT|SZ_PERCENT|SZ_AUTO|SZ_NEGATIVE),
  SZMASKDEF(MARGIN_LEFT,           SZ_INHERIT|SZ_PERCENT|SZ_AUTO|SZ_NEGATIVE),
  SZMASKDEF(MARGIN_RIGHT,          SZ_INHERIT|SZ_PERCENT|SZ_AUTO|SZ_NEGATIVE),
  SZMASKDEF(MARGIN_TOP,            SZ_INHERIT|SZ_PERCENT|SZ_AUTO|SZ_NEGATIVE),
  SZMASKDEF(MAX_HEIGHT,            SZ_INHERIT|SZ_PERCENT|SZ_NONE),
  SZMASKDEF(MAX_WIDTH,             SZ_INHERIT|SZ_PERCENT|SZ_NONE),
  SZMASKDEF(MIN_HEIGHT,            SZ_INHERIT|SZ_PERCENT|SZ_AUTO),
  SZMASKDEF(MIN_WIDTH,             SZ_INHERIT|SZ_PERCENT|SZ_AUTO),
  SZMASKDEF(PADDING_BOTTOM,        SZ_INHERIT|SZ_PERCENT),
  SZMASKDEF(PADDING_LEFT,          SZ_INHERIT|SZ_PERCENT),
  SZMASKDEF(PADDING_RIGHT,         SZ_INHERIT|SZ_PERCENT),
  SZMASKDEF(PADDING_TOP,           SZ_INHERIT|SZ_PERCENT),
  SZMASKDEF(RIGHT,                 SZ_INHERIT|SZ_PERCENT|SZ_AUTO|SZ_NEGATIVE),
  SZMASKDEF(TEXT_INDENT,           SZ_INHERIT|SZ_PERCENT|SZ_NEGATIVE),
  SZMASKDEF(TOP,                   SZ_INHERIT|SZ_PERCENT|SZ_AUTO|SZ_NEGATIVE),
  SZMASKDEF(WIDTH,                 SZ_INHERIT|SZ_PERCENT|SZ_AUTO),
  SZMASKDEF(LETTER_SPACING,        SZ_INHERIT|SZ_NORMAL|SZ_NEGATIVE),
  SZMASKDEF(WORD_SPACING,          SZ_INHERIT|SZ_NORMAL|SZ_NEGATIVE),
  SZMASKDEF(FLEX_BASIS,            SZ_INHERIT|SZ_PERCENT|SZ_AUTO),
  /* Gap percentages (rare; % of the content-box main size) are not
   * supported in flexbox stage A - a % gap invalidates the
   * declaration and falls back, per the usual degradation rule. */
  SZMASKDEF(ROW_GAP,               SZ_INHERIT),
  SZMASKDEF(COLUMN_GAP,            SZ_INHERIT),
};

static int propertyValuesSetFontSize(HtmlComputedValuesCreator*,CssProperty*);
static int propertyValuesSetLineHeight(HtmlComputedValuesCreator*,CssProperty*);
static int propertyValuesSetVerticalAlign(HtmlComputedValuesCreator*,CssProperty*);
static int propertyValuesSetFontStyle(HtmlComputedValuesCreator*,CssProperty*);
static int propertyValuesSetFontFamily(HtmlComputedValuesCreator*,CssProperty*);
static int propertyValuesSetFontWeight(HtmlComputedValuesCreator*,CssProperty*);

static int propertyValuesSetContent(HtmlComputedValuesCreator*,CssProperty*);

static int propertyValuesSetFlexGrow(HtmlComputedValuesCreator*,CssProperty*);
static int propertyValuesSetFlexShrink(HtmlComputedValuesCreator*,CssProperty*);
static int propertyValuesSetOrder(HtmlComputedValuesCreator*,CssProperty*);
static int propertyValuesSetBoxShadow(HtmlComputedValuesCreator*,CssProperty*);
static int
propertyValuesSetBackgroundSize(HtmlComputedValuesCreator*,CssProperty*);

static int
propertyValuesSetGridTemplateColumns(HtmlComputedValuesCreator*,CssProperty*);
static int
propertyValuesSetGridTemplateRows(HtmlComputedValuesCreator*,CssProperty*);
static int
propertyValuesSetGridColumnStart(HtmlComputedValuesCreator*,CssProperty*);
static int
propertyValuesSetGridColumnEnd(HtmlComputedValuesCreator*,CssProperty*);
static int
propertyValuesSetGridRowStart(HtmlComputedValuesCreator*,CssProperty*);
static int
propertyValuesSetGridRowEnd(HtmlComputedValuesCreator*,CssProperty*);

static int 
propertyValuesSetAutoInteger(HtmlComputedValuesCreator*,CssProperty*,int *);

static Tcl_Obj *propertyValuesObjFontSize(HtmlComputedValues*);
static Tcl_Obj *propertyValuesObjLineHeight(HtmlComputedValues*);
static Tcl_Obj *propertyValuesObjVerticalAlign(HtmlComputedValues*);
static Tcl_Obj *propertyValuesObjFontStyle(HtmlComputedValues*);
static Tcl_Obj *propertyValuesObjFontFamily(HtmlComputedValues*);
static Tcl_Obj *propertyValuesObjFontWeight(HtmlComputedValues*);

static Tcl_Obj *propertyValuesObjContent(HtmlComputedValues*);

static Tcl_Obj *propertyValuesObjFlexGrow(HtmlComputedValues*);
static Tcl_Obj *propertyValuesObjFlexShrink(HtmlComputedValues*);
static Tcl_Obj *propertyValuesObjOrder(HtmlComputedValues*);
static Tcl_Obj *propertyValuesObjBoxShadow(HtmlComputedValues*);
static Tcl_Obj *propertyValuesObjBackgroundSize(HtmlComputedValues*);

static Tcl_Obj *propertyValuesObjGridTemplateColumns(HtmlComputedValues*);
static Tcl_Obj *propertyValuesObjGridTemplateRows(HtmlComputedValues*);
static Tcl_Obj *propertyValuesObjGridColumnStart(HtmlComputedValues*);
static Tcl_Obj *propertyValuesObjGridColumnEnd(HtmlComputedValues*);
static Tcl_Obj *propertyValuesObjGridRowStart(HtmlComputedValues*);
static Tcl_Obj *propertyValuesObjGridRowEnd(HtmlComputedValues*);

#define CUSTOMDEF(x, y) {x, propertyValuesSet ## y, propertyValuesObj ## y}
static struct CustomDef {
  int eProp;
  int (*xSet)(HtmlComputedValuesCreator *, CssProperty *);
  Tcl_Obj *(*xObj)(HtmlComputedValues *);
} customdef[] = {
  CUSTOMDEF(CSS_PROPERTY_VERTICAL_ALIGN, VerticalAlign),
  CUSTOMDEF(CSS_PROPERTY_LINE_HEIGHT,    LineHeight),
  CUSTOMDEF(CSS_PROPERTY_FONT_SIZE,      FontSize),
  CUSTOMDEF(CSS_PROPERTY_FONT_WEIGHT,    FontWeight),
  CUSTOMDEF(CSS_PROPERTY_FONT_STYLE,     FontStyle),
  CUSTOMDEF(CSS_PROPERTY_FONT_FAMILY,    FontFamily),
  CUSTOMDEF(CSS_PROPERTY_CONTENT,        Content),
  CUSTOMDEF(CSS_PROPERTY_FLEX_GROW,      FlexGrow),
  CUSTOMDEF(CSS_PROPERTY_FLEX_SHRINK,    FlexShrink),
  CUSTOMDEF(CSS_PROPERTY_ORDER,          Order),
  CUSTOMDEF(CSS_PROPERTY_BOX_SHADOW,     BoxShadow),
  CUSTOMDEF(CSS_PROPERTY_BACKGROUND_SIZE, BackgroundSize),
  CUSTOMDEF(CSS_PROPERTY_GRID_TEMPLATE_COLUMNS, GridTemplateColumns),
  CUSTOMDEF(CSS_PROPERTY_GRID_TEMPLATE_ROWS,    GridTemplateRows),
  CUSTOMDEF(CSS_PROPERTY_GRID_COLUMN_START,     GridColumnStart),
  CUSTOMDEF(CSS_PROPERTY_GRID_COLUMN_END,       GridColumnEnd),
  CUSTOMDEF(CSS_PROPERTY_GRID_ROW_START,        GridRowStart),
  CUSTOMDEF(CSS_PROPERTY_GRID_ROW_END,          GridRowEnd),
};

static int inheritlist[] = {
    CSS_PROPERTY_LIST_STYLE_TYPE, CSS_PROPERTY_WHITE_SPACE,
    CSS_PROPERTY_TEXT_ALIGN,      CSS_PROPERTY_COLOR,
    CSS_PROPERTY_BORDER_SPACING,  CSS_PROPERTY_LINE_HEIGHT,
    CSS_PROPERTY_FONT_SIZE,       CSS_PROPERTY_FONT_STYLE,
    CSS_PROPERTY_FONT_WEIGHT,     CSS_PROPERTY_FONT_FAMILY,
    CSS_PROPERTY_TEXT_INDENT,     CSS_PROPERTY_BORDER_COLLAPSE,
    CSS_PROPERTY_CAPTION_SIDE,    CSS_PROPERTY_DIRECTION,
    CSS_PROPERTY_EMPTY_CELLS,     CSS_PROPERTY_FONT_VARIANT,
    CSS_PROPERTY_LETTER_SPACING,  CSS_PROPERTY_LIST_STYLE_IMAGE,
    CSS_PROPERTY_LIST_STYLE_TYPE, CSS_PROPERTY_LIST_STYLE_POSITION,
    CSS_PROPERTY_TEXT_TRANSFORM,  CSS_PROPERTY_VISIBILITY,
    CSS_PROPERTY_WORD_SPACING,    CSS_PROPERTY_CURSOR,
    CSS_PROPERTY_QUOTES
};

static int nolayoutlist[] = {
    CSS_PROPERTY_TEXT_DECORATION,
    CSS_PROPERTY_BACKGROUND_ATTACHMENT,
    CSS_PROPERTY_BACKGROUND_REPEAT,
    CSS_PROPERTY_VISIBILITY,
    CSS_PROPERTY_BACKGROUND_POSITION_X,
    CSS_PROPERTY_BACKGROUND_POSITION_Y,
    CSS_PROPERTY_BORDER_TOP_LEFT_RADIUS,
    CSS_PROPERTY_BORDER_TOP_RIGHT_RADIUS,
    CSS_PROPERTY_BORDER_BOTTOM_RIGHT_RADIUS,
    CSS_PROPERTY_BORDER_BOTTOM_LEFT_RADIUS,
    CSS_PROPERTY_BOX_SHADOW,
    CSS_PROPERTY_BACKGROUND_SIZE
};


/*
 *---------------------------------------------------------------------------
 *
 * getPropertyDef --
 *
 * Results:
 *
 * Side effects:
 *     This function is not threadsafe.
 *
 *---------------------------------------------------------------------------
 */
static PropertyDef *getPropertyDef(int eProp){
    static int isInit = 0;
    static PropertyDef *a[CSS_PROPERTY_MAX_PROPERTY+1];
 
    assert(eProp >= 0);
    assert(eProp <= CSS_PROPERTY_MAX_PROPERTY);

    if (0 == isInit) {
        int i;
        memset(a, 0, (CSS_PROPERTY_MAX_PROPERTY+1) * sizeof(PropertyDef *));
        for (i = 0; i < sizeof(propdef)/sizeof(PropertyDef); i++){
            int eCss = propdef[i].eProp;
            assert(eCss >= 0 && eCss <= CSS_PROPERTY_MAX_PROPERTY);
            a[eCss] = &propdef[i];
        } 
        for (i = 0; i < sizeof(sizemskdef)/sizeof(struct SizemaskDef); i++){
          a[sizemskdef[i].eProp]->setsizemask = sizemskdef[i].mask;
        }
        for (i = 0; i < sizeof(customdef)/sizeof(struct CustomDef); i++){
          a[customdef[i].eProp]->xSet = customdef[i].xSet;
          a[customdef[i].eProp]->xObj = customdef[i].xObj;
        }
        for (i = 0; i < sizeof(inheritlist)/sizeof(int); i++){
            if (a[inheritlist[i]]) {
                a[inheritlist[i]]->isInherit = 1;
            }
        }
        for (i = 0; i < sizeof(nolayoutlist)/sizeof(int); i++){
            if (a[nolayoutlist[i]]) {
                a[nolayoutlist[i]]->isNolayout = 1;
            }
        }
        isInit = 1;
    }
    return a[eProp];
}


/*
 *---------------------------------------------------------------------------
 *
 * HtmlPropertyToString --
 *
 *     Return a pointer to a string representation of the CSS specified
 *     value contained in argument pProp. *pzFree is set to the value
 *     of a pointer (possibly NULL) that should be passed to HtmlFree(0, )
 *     when the returned string is no longer required. Example:
 *
 *         char *zFree;
 *         char *zString;
 * 
 *         zString = propertyToString(pProp, &zFree);
 *         // Use zString for something (i.e. print to stdout)
 *         HtmlFree(0, zFree);
 *
 * Results:
 *     Pointer to string representation of property pProp.
 *
 * Side effects:
 *     None.
 *
 *---------------------------------------------------------------------------
 */
char *
HtmlPropertyToString(pProp, pzFree)
    CssProperty *pProp;
    char **pzFree;
{
    char *zRet = (char *)HtmlCssPropertyGetString(pProp);
    *pzFree = 0;

    if (!zRet) {
        if (
            pProp->eType == CSS_TYPE_TCL || 
            pProp->eType == CSS_TYPE_URL ||
            pProp->eType == CSS_TYPE_ATTR
        ) {
            int nBytes = strlen(pProp->v.zVal) + 7;
            zRet = HtmlAlloc("HtmlPropertyToString()", nBytes);
            sprintf(zRet, "%s(%s)", 
                    (pProp->eType==CSS_TYPE_TCL)?"tcl":
                    (pProp->eType==CSS_TYPE_URL)?"url":
                    "attr", pProp->v.zVal
            );
        } else if (pProp->eType == CSS_TYPE_LIST) {
            return "List";
        } else {
            char *zSym = 0;
            char *zFunc = 0;
            switch (pProp->eType) {
                case CSS_TYPE_EM:         zSym = "em"; break;
                case CSS_TYPE_REM:        zSym = "rem"; break;
                case CSS_TYPE_VW:         zSym = "vw"; break;
                case CSS_TYPE_VH:         zSym = "vh"; break;
                case CSS_TYPE_VMIN:       zSym = "vmin"; break;
                case CSS_TYPE_VMAX:       zSym = "vmax"; break;
                case CSS_TYPE_PX:         zSym = "px"; break;
                case CSS_TYPE_PT:         zSym = "pt"; break;
                case CSS_TYPE_PC:         zSym = "pc"; break;
                case CSS_TYPE_EX:         zSym = "ex"; break;
                case CSS_TYPE_PERCENT:    zSym = "%"; break;
                case CSS_TYPE_FLOAT:      zSym = ""; break;
                case CSS_TYPE_CENTIMETER: zSym = "cm"; break;
                case CSS_TYPE_INCH:       zSym = "in"; break;
                case CSS_TYPE_MILLIMETER: zSym = "mm"; break;
                case CSS_TYPE_ATTR:       zFunc = "attr"; break;
                case CSS_TYPE_COUNTER:    zFunc = "counter"; break;
                case CSS_TYPE_COUNTERS:   zFunc = "counters"; break;
                case CSS_TYPE_CALCPCT: {
                    int iPacked = (int)pProp->v.rVal;
                    int iPx = HTML_CALCPCT_PX(iPacked);
                    zRet = HtmlAlloc("HtmlPropertyToString()", 64);
                    sprintf(zRet, "calc(%.12g%% %c %dpx)",
                        ((double)HTML_CALCPCT_PCNT(iPacked)) / 100.0,
                        (iPx < 0) ? '-' : '+', (iPx < 0) ? -iPx : iPx);
                    *pzFree = zRet;
                    return zRet;
                }
                default:
                    assert(!"Unknown CssProperty.eType value");
            }

            if (zSym) {
                zRet = HtmlAlloc("HtmlPropertyToString()", 128);
                sprintf(zRet, "%.2f%s", pProp->v.rVal, zSym);
            } else if (zFunc) {
                zRet = HtmlAlloc("HtmlPropertyToString()", 
                    strlen(zFunc) + strlen(pProp->v.zVal) + 3
                );
                sprintf(zRet, "%s(%s)", zFunc, pProp->v.zVal);
            }
        }
        *pzFree = zRet;
    }

    return zRet;
}

/*
 *---------------------------------------------------------------------------
 *
 * pixelsToPoints --
 *
 *     Convert a pixel length to points (1/72 of an inch). 
 *
 *     Note: An "inch" is an anachronism still in use in some of the more
 *           stubborn countries. It is equivalent to approximately 25.4
 *           millimeters. 
 *
 * Results:
 *     Integer length in points.
 *
 * Side effects:
 *     None.
 *
 *---------------------------------------------------------------------------
 */
static float 
pixelsToPoints(p, pixels)
    HtmlComputedValuesCreator *p;
    int pixels;
{
    double mm;
    Tcl_Obj *pObj = Tcl_NewIntObj(pixels);
    Tcl_IncrRefCount(pObj);
    Tk_GetMMFromObj(p->pTree->interp, p->pTree->tkwin, pObj, &mm);
    Tcl_DecrRefCount(pObj);
    return (mm * 72.0 / 25.4);
}

/*
 *---------------------------------------------------------------------------
 *
 * physicalToPixels --
 *
 *     This function is a wrapper around Tk_GetPixels(), used to convert
 *     physical units to pixels. The first argument is the layout-context.
 *     The second argument is the distance in terms of the physical unit
 *     being converted from. The third argument determines the unit type,
 *     as follows:
 *
 *         Character          Unit
 *         ------------------------------
 *         'c'                Centimeters
 *         'i'                Inches
 *         'm'                Millimeters
 *         'p'                Points (1 point = 1/72 inches)
 *
 *     The value returned is the distance in pixels.
 *
 * Results:
 *     None.
 *
 * Side effects:
 *     None.
 *
 *---------------------------------------------------------------------------
 */
static int 
physicalToPixels(p, rVal, type)
    HtmlComputedValuesCreator *p;
    double rVal;
    char type;
{
    char zBuf[64];
    int pixels;
    sprintf(zBuf, "%f%c", rVal, type);
    Tk_GetPixels(p->pTree->interp, p->pTree->tkwin, zBuf, &pixels);
    return pixels;
}

/*
 *---------------------------------------------------------------------------
 *
 * propertyValuesSetFontStyle --
 *
 *     Keywords 'italic' and 'oblique' map to a Tk italic font. Keyword
 *     'normal' maps to a non-italic font. Any other property value is
 *     rejected as a type-mismatch.
 *
 * Results: 
 *     0 if value is successfully set. 1 if the value of *pProp is not a valid
 *     a value for the 'font-style' property.
 *
 * Side effects:
 *
 *---------------------------------------------------------------------------
 */
static int 
propertyValuesSetFontStyle(p, pProp)
    HtmlComputedValuesCreator *p;
    CssProperty *pProp;
{
    int eType = pProp->eType;
    if (eType == CSS_CONST_INHERIT) {
        int i = HtmlNodeComputedValues(p->pParent)->fFont->pKey->isItalic;;
        p->fontKey.isItalic = i;
    }else if (eType == CSS_CONST_ITALIC || eType == CSS_CONST_OBLIQUE) {
        p->fontKey.isItalic = 1;
    } else if (eType == CSS_CONST_NORMAL) {
        p->fontKey.isItalic = 0;
    } else {
        return 1;
    }
    return 0;
}


static int propertyValuesSetEnum(HtmlComputedValuesCreator *, unsigned char*, unsigned char *, CssProperty *);

static int
contentCounter(pTree, pProp, zOut, nOut)
    HtmlTree *pTree;
    CssProperty *pProp;
    char *zOut;
    int nOut;
{
    const char *zCounter; int nCounter;
    const char *zStyle; int nStyle;

    CssProperty *pCounter;

    int iValue;
    unsigned char eStyle = CSS_CONST_DECIMAL;

    zCounter = HtmlCssGetNextCommaListItem(pProp->v.zVal, -1, &nCounter);
    zStyle = HtmlCssGetNextCommaListItem(&zCounter[nCounter], -1, &nStyle);

    pCounter = HtmlCssStringToProperty(zCounter, nCounter);
    if (zStyle) {
        CssProperty *pStyle;
        unsigned char *options; 
        options = HtmlCssEnumeratedValues(CSS_PROPERTY_LIST_STYLE_TYPE);
        pStyle = HtmlCssStringToProperty(zStyle, nStyle);
        if (propertyValuesSetEnum(0, &eStyle, options, pStyle)) {
            /* Unknown style type */
            return 1;
        }
        HtmlFree(pStyle);
    }

    zCounter = HtmlCssPropertyGetString(pCounter);
    iValue = HtmlStyleCounter(pTree, zCounter);

    HtmlLayoutMarkerBox(eStyle, iValue, 0, zOut);

    HtmlFree(pCounter);

    return 0;
}

static int
contentCounters(pTree, pProp, zOut, nOut)
    HtmlTree *pTree;
    CssProperty *pProp;
    char *zOut;
    int nOut;
{
    const char *zCounter; int nCounter;
    const char *zStyle; int nStyle;
    const char *zSep; int nSep;

    CssProperty *pCounter;
    CssProperty *pSep;

    unsigned char eStyle = CSS_CONST_DECIMAL;

    int aValue[128];
    int nValue;
    int ii;

    zCounter = HtmlCssGetNextCommaListItem(pProp->v.zVal, -1, &nCounter);
    zSep = HtmlCssGetNextCommaListItem(&zCounter[nCounter], -1, &nSep);
    zStyle = HtmlCssGetNextCommaListItem(&zSep[nSep], -1, &nStyle);

    pCounter = HtmlCssStringToProperty(zCounter, nCounter);
    pSep = HtmlCssStringToProperty(zSep, nSep);
    zCounter = HtmlCssPropertyGetString(pCounter);

    if (!zCounter || !pSep || pSep->eType != CSS_TYPE_STRING) {
        HtmlFree(pCounter);
        HtmlFree(pSep);
        return 1;
    }
    zSep = HtmlCssPropertyGetString(pSep);

    if (zStyle) {
        CssProperty *pStyle;
        unsigned char *options; 
        options = HtmlCssEnumeratedValues(CSS_PROPERTY_LIST_STYLE_TYPE);
        pStyle = HtmlCssStringToProperty(zStyle, nStyle);
        propertyValuesSetEnum(0, &eStyle, options, pStyle);
        HtmlFree(pStyle);
    }

    nValue = HtmlStyleCounters(pTree, zCounter, aValue, 128);
    assert(nValue > 0);    /* Otherwise zOut[] will never be initialized */

    for (ii = 0; ii < nValue; ii++) {
        if (ii != 0) {
            strcat(zOut, zSep);
            zOut = &zOut[strlen(zOut)];
        }
        HtmlLayoutMarkerBox(eStyle, aValue[ii], 0, zOut);
        zOut = &zOut[strlen(zOut)];
    }

    HtmlFree(pCounter);
    HtmlFree(pSep);
    return 0;
}

static int 
propertyValuesSetContent(p, pProp)
    HtmlComputedValuesCreator *p;
    CssProperty *pProp;
{
    if (p->pzContent) {
        p->pContent = pProp;
    }
    return 0;
}

static void
propertyValuesCalculateContent(p)
    HtmlComputedValuesCreator *p;
{
    int ii;
    int nOut = 0;
    char *zOut = 0;
    CssProperty *pProp = p->pContent;

    CssProperty **apProp;
    assert(p->pzContent);

    assert(pProp->eType == CSS_TYPE_LIST);
    apProp = (CssProperty **)pProp->v.p;
    for (ii = 0; apProp[ii]; ii++) {
        char zCounter[512];
        const char *z = 0;
        switch (apProp[ii]->eType) {

            case CSS_TYPE_STRING:
                z = apProp[ii]->v.zVal;
                break;

            case CSS_TYPE_ATTR:
                z = HtmlNodeAttr(p->pNode, apProp[ii]->v.zVal);
                break;

            case CSS_TYPE_COUNTER:
                contentCounter(p->pTree, apProp[ii], zCounter, 512);
                z = zCounter;
                break;

            case CSS_TYPE_COUNTERS:
                contentCounters(p->pTree, apProp[ii], zCounter, 512);
                z = zCounter;
                break;
        }

        if (z) {
            int n = strlen(z);
            zOut = HtmlRealloc("zContent", zOut, nOut + n + 1);
            strcpy(&zOut[nOut], z);
            nOut += n;
        }
    }
    *(p->pzContent) = zOut;
}

/*
 *---------------------------------------------------------------------------
 *
 * propertyValuesSetAutoInteger --
 *
 *     Set the value of the 'z-index' property (either an integer or "auto").
 *     This procedure is also used for the custom Tkhtml3 properties:
 *
 *        -tkhtml-ordered-list-start
 *        -tkhtml-ordered-list-value
 *
 * Results: 
 *     0 if value is successfully set. 1 if the value of *pProp is not a valid
 *     a value for the 'font-weight' property.
 *
 * Side effects:
 *
 *---------------------------------------------------------------------------
 */
static int
propertyValuesSetAutoInteger(p, pProp, piVal)
    HtmlComputedValuesCreator *p;
    CssProperty *pProp;
    int *piVal;
{
    if (pProp->eType == CSS_TYPE_FLOAT) {
        *piVal = (int)pProp->v.rVal;
    }else if (pProp->eType == CSS_CONST_AUTO) {
        *piVal = PIXELVAL_AUTO;
    }else{
        /* Type mismatch */
        return 1;
    }
    return 0;
}

/*
 *---------------------------------------------------------------------------
 *
 * propertyValuesSetFlexGrow --
 * propertyValuesSetFlexShrink --
 * propertyValuesSetOrder --
 *
 *     'flex-grow' and 'flex-shrink' accept a non-negative <number>,
 *     stored as (value * 100) so that fractional factors like 0.5
 *     survive integer storage. 'order' accepts an <integer> (may be
 *     negative; non-integral numbers are a type mismatch).
 *
 * Results:
 *     0 if the value is successfully set, 1 on type mismatch.
 *
 *---------------------------------------------------------------------------
 */
static int
propertyValuesSetFlexGrow(p, pProp)
    HtmlComputedValuesCreator *p;
    CssProperty *pProp;
{
    if (pProp->eType == CSS_CONST_INHERIT) {
        HtmlNode *pParent = p->pParent;
        if (pParent) {
            p->values.iFlexGrow = HtmlNodeComputedValues(pParent)->iFlexGrow;
        }
        return 0;
    }
    if (pProp->eType == CSS_TYPE_FLOAT && pProp->v.rVal >= 0.0) {
        p->values.iFlexGrow = INTEGER(pProp->v.rVal * 100.0);
        return 0;
    }
    return 1;
}

static int
propertyValuesSetFlexShrink(p, pProp)
    HtmlComputedValuesCreator *p;
    CssProperty *pProp;
{
    if (pProp->eType == CSS_CONST_INHERIT) {
        HtmlNode *pParent = p->pParent;
        if (pParent) {
            p->values.iFlexShrink =
                HtmlNodeComputedValues(pParent)->iFlexShrink;
        }
        return 0;
    }
    if (pProp->eType == CSS_TYPE_FLOAT && pProp->v.rVal >= 0.0) {
        p->values.iFlexShrink = INTEGER(pProp->v.rVal * 100.0);
        return 0;
    }
    return 1;
}

static int
propertyValuesSetOrder(p, pProp)
    HtmlComputedValuesCreator *p;
    CssProperty *pProp;
{
    if (pProp->eType == CSS_CONST_INHERIT) {
        HtmlNode *pParent = p->pParent;
        if (pParent) {
            p->values.iOrder = HtmlNodeComputedValues(pParent)->iOrder;
        }
        return 0;
    }
    if (pProp->eType == CSS_TYPE_FLOAT) {
        int iVal = (int)pProp->v.rVal;
        if ((double)iVal == pProp->v.rVal) {
            p->values.iOrder = iVal;
            return 0;
        }
    }
    return 1;
}

static Tcl_Obj *
propertyValuesObjFlexGrow(p)
    HtmlComputedValues *p;
{
    char zBuf[64];
    sprintf(zBuf, "%.12g", ((double)p->iFlexGrow) / 100.0);
    return Tcl_NewStringObj(zBuf, -1);
}

static Tcl_Obj *
propertyValuesObjFlexShrink(p)
    HtmlComputedValues *p;
{
    char zBuf[64];
    sprintf(zBuf, "%.12g", ((double)p->iFlexShrink) / 100.0);
    return Tcl_NewStringObj(zBuf, -1);
}

static Tcl_Obj *
propertyValuesObjOrder(p)
    HtmlComputedValues *p;
{
    return Tcl_NewIntObj(p->iOrder);
}

/*
 *---------------------------------------------------------------------------
 *
 * propertyValuesSetFontWeight --
 *
 *     Keywords 'bold' and 'bolder', and numeric values greater than 550 map to
 *     a Tk bold font. Keywords 'normal' and 'lighter', along with numeric
 *     values less than 550 map to a non-bold font. Any other property value is
 *     rejected as a type-mismatch.
 *
 * Results: 
 *     0 if value is successfully set. 1 if the value of *pProp is not a valid
 *     a value for the 'font-weight' property.
 *
 * Side effects:
 *
 *---------------------------------------------------------------------------
 */
static int 
propertyValuesSetFontWeight(p, pProp)
    HtmlComputedValuesCreator *p;
    CssProperty *pProp;
{
    int eType = pProp->eType;
    if (eType == CSS_CONST_INHERIT) {
        HtmlNode *pParent = p->pParent;
        if (pParent) {
            int i = HtmlNodeComputedValues(pParent)->fFont->pKey->isBold;
            p->fontKey.isBold = i;
        }
    }
    else if (
        eType == CSS_CONST_BOLD || 
        eType == CSS_CONST_BOLDER ||
        (eType == CSS_TYPE_FLOAT && pProp->v.rVal > 550.0)
    ) {
        p->fontKey.isBold = 1;
    }
    else if (
        eType == CSS_CONST_NORMAL || 
        eType == CSS_CONST_LIGHTER ||
        (eType == CSS_TYPE_FLOAT && pProp->v.rVal < 550.0)
    ) {
        p->fontKey.isBold = 0;
    } else {
        return 1;
    }
    return 0;
}

/*
 *---------------------------------------------------------------------------
 *
 * propertyValuesSetFontFamily --
 *
 *     Just copy the pointer, not the string.
 *
 * Results: 
 *     0 if value is successfully set. 1 if the value of *pProp is not a valid
 *     a value for the 'font-family' property.
 *
 * Side effects:
 *
 *---------------------------------------------------------------------------
 */
static int 
propertyValuesSetFontFamily(p, pProp)
    HtmlComputedValuesCreator *p;
    CssProperty *pProp;
{
    const char *z;

    /* Handle 'inherit' */
    if (pProp->eType == CSS_CONST_INHERIT) {
        HtmlNode *pParent = p->pParent;
        if (pParent) {
            z = HtmlNodeComputedValues(pParent)->fFont->pKey->zFontFamily;
            p->fontKey.zFontFamily = z;
        }
        return 0;
    }

    z = HtmlCssPropertyGetString(pProp);
    if (!z) {
        return 1;
    }
    p->fontKey.zFontFamily = z;
    return 0;
}

static Tcl_Obj*
propertyValuesObjFontSize(p)
    HtmlComputedValues *p;
{
    char zBuf[64];
    int iFontSize = p->fFont->pKey->iFontSize;
    if (iFontSize >= 0) {
        sprintf(zBuf, "%.3fpts", (float)iFontSize / HTML_IFONTSIZE_SCALE);
    } else {
        sprintf(zBuf, "%dpx", -1 * iFontSize / HTML_IFONTSIZE_SCALE);
    }
    return Tcl_NewStringObj(zBuf, -1);
}
static Tcl_Obj*
propertyValuesObjFontStyle(p)
    HtmlComputedValues *p;
{
    if (p->fFont->pKey->isItalic) {
        return Tcl_NewStringObj("italic", -1);
    }
    return Tcl_NewStringObj("normal", -1);
}
static Tcl_Obj*
propertyValuesObjFontFamily(p)
    HtmlComputedValues *p;
{
    return Tcl_NewStringObj(p->fFont->pKey->zFontFamily, -1);
}
static Tcl_Obj*
propertyValuesObjFontWeight(p)
    HtmlComputedValues *p;
{
    if (p->fFont->pKey->isBold) {
        return Tcl_NewStringObj("bold", -1);
    }
    return Tcl_NewStringObj("normal", -1);
}
static Tcl_Obj*
propertyValuesObjContent(p)
    HtmlComputedValues *p;
{
    return Tcl_NewStringObj("", -1);
}
static Tcl_Obj*
propertyValuesObjLineHeight(p)
    HtmlComputedValues *p;
{
    char zBuf[64];
    int iVal = p->iLineHeight;
    assert(0 == (p->mask & PROP_MASK_LINE_HEIGHT));
    if (iVal == PIXELVAL_NORMAL) {
        sprintf(zBuf, "normal");
    } else if (iVal < 0) {
        sprintf(zBuf, "%.2f", (float)iVal * -0.01);
    } else {
        sprintf(zBuf, "%dpx", iVal);
    }
    return Tcl_NewStringObj(zBuf, -1);
}
static Tcl_Obj*
propertyValuesObjVerticalAlign(p)
    HtmlComputedValues *p;
{
    char zBuf[64];
    if (p->eVerticalAlign) {
        const char *zValue = HtmlCssConstantToString(p->eVerticalAlign);
        return Tcl_NewStringObj(zValue, -1);
    }
    sprintf(zBuf, "%dpx", p->iVerticalAlign);
    return Tcl_NewStringObj(zBuf, -1);
}
 
static int normalizeFontSize(p, pNode)
    HtmlComputedValuesCreator *p;
    HtmlNode *pNode;
{
    int iFontSize = HtmlNodeComputedValues(pNode)->fFont->pKey->iFontSize;
    if (iFontSize >= 0) {
        return iFontSize;
    } else {
        return pixelsToPoints(p, iFontSize * -1);
    }
}

/*
 *---------------------------------------------------------------------------
 *
 * propertyValuesSetFontSize --
 *
 *     This function sets the HtmlComputedValuesCreator.fontKey.iFontSize
 *     variable in *p based on the value stored in property *pProp. This
 *     function handles the value 'inherit'.
 *
 * Results: 
 *     0 if value is successfully set. 1 if the value of *pProp is not a valid
 *     a value for the 'font-size' property.
 *
 * Side effects:
 *
 *---------------------------------------------------------------------------
 */
static int 
propertyValuesSetFontSize(p, pProp)
    HtmlComputedValuesCreator *p;
    CssProperty *pProp;
{
    int iPoints = 0;
    int iPixels = 0;
    double iScale = -1.0;
    assert(pProp);

    /* Handle 'inherit' separately. */
    if (pProp->eType == CSS_CONST_INHERIT) {
        HtmlNode *pParent = p->pParent;
        if (pParent) {
            int i = HtmlNodeComputedValues(pParent)->fFont->pKey->iFontSize;
            p->fontKey.iFontSize = i;
        }
        return 0;
    }

    switch (pProp->eType) {
        /* Font-size is in terms of parent node font size */
        case CSS_TYPE_EM:
            iScale = (double)pProp->v.rVal;
            break;

        /* Font-size in terms of the root element font size. If the
         * root element itself is being styled (its computed values do
         * not exist yet), treat 1rem like 1em - for the root, em and
         * rem resolve against the same (initial) font size anyway.
         */
        case CSS_TYPE_REM: {
            HtmlNode *pRoot = p->pTree->pRoot;
            HtmlComputedValues *pRootV = 0;
            if (pRoot && pRoot != p->pNode) {
                pRootV = HtmlNodeComputedValues(pRoot);
            }
            if (pRootV) {
                p->fontKey.iFontSize =
                        pRootV->fFont->pKey->iFontSize * pProp->v.rVal;
                return 0;
            }
            iScale = (double)pProp->v.rVal;
            break;
        }
        case CSS_TYPE_EX: {
            HtmlNode *pParent = p->pParent;
            if (pParent) {
                HtmlFont *pFont = HtmlNodeComputedValues(pParent)->fFont;
                iScale = (double)pProp->v.rVal * 
                    ((double)(pFont->ex_pixels) / (double)(pFont->em_pixels));
            } else {
                iScale = 1.0;    /* Just to prevent type-mismatch error */
            }
            break;
        }
        case CSS_TYPE_PERCENT:
            iScale = pProp->v.rVal * 0.01;
            break;

        case CSS_CONST_SMALLER: {
            HtmlNode *pParent = p->pParent;
            if (pParent) {
                int ii;
                int *aSize = p->pTree->aFontSizeTable;
                int ps = normalizeFontSize(p, pParent);
                int points = ps / HTML_IFONTSIZE_SCALE;
                for (ii = 1; ii < 7 && aSize[ii] < points; ii++);
                iPoints = ps + (aSize[ii-1] - aSize[ii]) * HTML_IFONTSIZE_SCALE;
            } else {
                iPoints = p->pTree->aFontSizeTable[2] * HTML_IFONTSIZE_SCALE;
            }
            break;
        }
        case CSS_CONST_LARGER: {
            HtmlNode *pParent = p->pParent;
            if (pParent) {
                int ii;
                int *aSize = p->pTree->aFontSizeTable;
                int ps = normalizeFontSize(p, pParent);
                int points = ps / HTML_IFONTSIZE_SCALE;
                for (ii = 0; ii < 6 && aSize[ii] < points; ii++);
                iPoints = ps + (aSize[ii+1] - aSize[ii]) * HTML_IFONTSIZE_SCALE;
            } else {
                iPoints = p->pTree->aFontSizeTable[2] * HTML_IFONTSIZE_SCALE;
            }
            break;
        }

        /* Font-size is in terms of the font-size table */
        case CSS_CONST_XX_SMALL:
            iPoints = p->pTree->aFontSizeTable[0];
            iPoints = iPoints * HTML_IFONTSIZE_SCALE;
            break;
        case CSS_CONST_X_SMALL:
            iPoints = p->pTree->aFontSizeTable[1];
            iPoints = iPoints * HTML_IFONTSIZE_SCALE;
            break;
        case CSS_CONST_SMALL:
            iPoints = p->pTree->aFontSizeTable[2];
            iPoints = iPoints * HTML_IFONTSIZE_SCALE;
            break;
        case CSS_CONST_MEDIUM:
            iPoints = p->pTree->aFontSizeTable[3];
            iPoints = iPoints * HTML_IFONTSIZE_SCALE;
            break;
        case CSS_CONST_LARGE:
            iPoints = p->pTree->aFontSizeTable[4];
            iPoints = iPoints * HTML_IFONTSIZE_SCALE;
            break;
        case CSS_CONST_X_LARGE:
            iPoints = p->pTree->aFontSizeTable[5];
            iPoints = iPoints * HTML_IFONTSIZE_SCALE;
            break;
        case CSS_CONST_XX_LARGE:
            iPoints = p->pTree->aFontSizeTable[6];
            iPoints = iPoints * HTML_IFONTSIZE_SCALE;
            break;

        /* Font-size is in physical units (except points or picas) */
        case CSS_TYPE_CENTIMETER:
            iPixels = physicalToPixels(p, pProp->v.rVal, 'c');
            break;
        case CSS_TYPE_MILLIMETER:
            iPixels = physicalToPixels(p, pProp->v.rVal, 'm');
            break;
        case CSS_TYPE_INCH:
            iPixels = physicalToPixels(p, pProp->v.rVal, 'i');
            break;

        /* Font-size is in pixels */
        case CSS_TYPE_PX:
            iPixels = INTEGER(pProp->v.rVal);
            break;

        /* Font-size in viewport units ("fluid typography") */
        case CSS_TYPE_VW:
        case CSS_TYPE_VH:
        case CSS_TYPE_VMIN:
        case CSS_TYPE_VMAX: {
            int vw, vh, ref;
            HtmlViewportSize(p->pTree, &vw, &vh);
            switch (pProp->eType) {
                case CSS_TYPE_VW:   ref = vw; break;
                case CSS_TYPE_VH:   ref = vh; break;
                case CSS_TYPE_VMIN: ref = MIN(vw, vh); break;
                default:            ref = MAX(vw, vh); break;
            }
            iPixels = INTEGER(pProp->v.rVal * (double)ref / 100.0);
            break;
        }

        /* Font-size is already in points or picas*/
        case CSS_TYPE_PC:
            iPoints = (int)(pProp->v.rVal * HTML_IFONTSIZE_SCALE / 12.0);
            break;
        case CSS_TYPE_PT:
            iPoints = INTEGER(HTML_IFONTSIZE_SCALE * pProp->v.rVal);
            break;

        default:   /* Type-mismatch error */
            return 1;
    }

    if (iPixels > 0) {
        p->fontKey.iFontSize = HTML_IFONTSIZE_SCALE * iPixels * -1;
    } else if (iPoints > 0) {
        p->fontKey.iFontSize = iPoints;
    } else if (iScale > 0.0) {
       HtmlNode *pParent = p->pParent;
       if (pParent) {
           HtmlFont *pFont = HtmlNodeComputedValues(pParent)->fFont;
           p->fontKey.iFontSize = pFont->pKey->iFontSize * iScale;
       }
    } else {
        return 1;
    }

    return 0;
}

static unsigned char *
getInheritPointer(p, pVar)
    HtmlComputedValuesCreator *p;
    unsigned char *pVar;
{
    const int values_offset = offsetof(HtmlComputedValuesCreator, values);
    const int fontkey_offset = offsetof(HtmlComputedValuesCreator, fontKey);
    const int values_end = values_offset + sizeof(HtmlComputedValues);

#ifndef NDEBUG
    const int fontkey_end = fontkey_offset + sizeof(HtmlFontKey);
#endif

    int offset = pVar - (unsigned char *)p;
    HtmlNode *pParent = p->pParent;

    assert(
        values_offset >= 0 &&
        fontkey_offset >= 0 &&
        values_end > 0 && values_end > values_offset &&
        fontkey_end > 0 && fontkey_end > fontkey_offset
    );

    assert(offset >= 0);
    assert(
        (offset >= values_offset && offset < values_end) ||
        (offset >= fontkey_offset && offset < fontkey_end)
    );

    if (pParent) {
        unsigned char *pV; 

        if (offset >= values_offset && offset < values_end) {
            pV = (unsigned char *)HtmlNodeComputedValues(pParent);
            assert(pV);
            return (pV + (offset - values_offset));
        } else {
            pV = (unsigned char *)HtmlNodeComputedValues(pParent)->fFont->pKey;
            assert(pV);
            return (pV + (offset - fontkey_offset));
        }
    }

    return 0;
}

/*
 *---------------------------------------------------------------------------
 *
 * propertyValuesSetEnum --
 *
 *     aOptions is a 0-terminated list of uchars (all CSS_CONST_XXX values).
 *     If pProp contains a constant string that matches an entry in aOptions,
 *     copy the constant value to *pEVar and return 0. Otherwise return 1 and
 *     leave *pEVar untouched.
 *
 * Results:
 *     See above.
 *
 * Side effects:
 *     May copy pProp->eType to *pEVar.
 *
 *---------------------------------------------------------------------------
 */
static int 
propertyValuesSetEnum(p, pEVar, aOptions, pProp)
    HtmlComputedValuesCreator *p;
    unsigned char *pEVar;
    unsigned char *aOptions;
    CssProperty *pProp;
{
    int val = pProp->eType;
    unsigned char *pOpt;

    if (val == CSS_CONST_INHERIT) {
        unsigned char *pInherit = getInheritPointer(p, pEVar);
        if (pInherit) {
            *pEVar = *pInherit;
        }
        return 0;
    }

    for (pOpt = aOptions; *pOpt; pOpt++) {
        if (*pOpt == val) {
            *pEVar = (unsigned char)val;
            return 0;
        }
    }
    return 1;
}

static void 
decrementColorRef(pTree, pColor)
    HtmlTree *pTree;
    HtmlColor *pColor;
{
    if (pColor) {
        pColor->nRef--;
        assert(pColor->nRef >= 0);
        if (pColor->nRef == 0) {
            Tcl_HashEntry *pEntry;
            pEntry = Tcl_FindHashEntry(&pTree->aColor, pColor->zColor);
            Tcl_DeleteHashEntry(pEntry);
            if (pColor->xcolor) {
                Tk_FreeColor(pColor->xcolor);
            }
            HtmlFree(pColor);
        }
    }
}

#ifndef NDEBUG
static int 
dumpColorTable(pTree)
    HtmlTree *pTree;
{
    Tcl_HashSearch search;
    Tcl_HashEntry *pEntry;
    int iRet = 0;
    for (
        pEntry = Tcl_FirstHashEntry(&pTree->aColor, &search);
        pEntry;
        pEntry = Tcl_NextHashEntry(&search)
    ) {
        HtmlColor *pColor = Tcl_GetHashValue(pEntry);
        printf("%p -> {%s (%d) %p}\n", 
            Tcl_GetHashKey(&pTree->aColor, pEntry), 
            pColor->zColor, pColor->nRef, pColor->xcolor
        );
        iRet++;
    }
    return iRet;
}
#endif

/*
 *---------------------------------------------------------------------------
 *
 * propertyValuesSetColor --
 *
 *     Css property pProp contains a color-name. Set *pCVar (part of an
 *     HtmlComputedValues structure) to point to the corresponding entry in the 
 *     pTree->aColor array. The entry may be created if required.
 *
 * Results: 
 *     0 if *pCVar is set correctly. If pProp cannot be parsed as a color name,
 *     1 is returned and *pCVar remains unmodified.
 *
 * Side effects:
 *     May set *pCVar.
 *
 *---------------------------------------------------------------------------
 */
/* Sentinel HtmlColor for the CSS3 'currentColor' keyword. Color fields
 * left pointing here are replaced by the computed value of 'color' in
 * HtmlComputedValuesFinish(). The large initial refcount keeps
 * decrementColorRef() from ever trying to free (or hash-delete) it.
 */
static HtmlColor sColorCurrent = { 1000000000, "currentColor", 0 };

static int
propertyValuesSetColor(p, pCVar, pProp)
    HtmlComputedValuesCreator *p;
    HtmlColor **pCVar;
    CssProperty *pProp;
{
    Tcl_HashEntry *pEntry;
    int newEntry = 0;
    const char *zColor;
    HtmlColor *cVal = 0;
    HtmlTree *pTree = p->pTree;

    if (pProp->eType == CSS_CONST_INHERIT) {
        HtmlColor **pInherit = (HtmlColor **)getInheritPointer(p, pCVar);
        assert(pInherit);
        cVal = *pInherit;
        goto setcolor_out;
    }
    if (pProp->eType == CSS_CONST__TKHTML_NO_COLOR) {
        goto setcolor_out;
    }

    /* According to CSS2.1, a color value must be either one of the 
     * keyword colors, or a numeric color specification. We modify
     * this slightly so that any Tk color can be used as a keyword (but
     * not as a string).
     */
    if (pProp->eType == CSS_TYPE_STRING) {
        return 1;
    }

    zColor = HtmlCssPropertyGetString(pProp);
    if (!zColor || !zColor[0]) return 1;

    /* CSS3 'currentColor'. On the 'color' property itself it means
     * "inherit"; on every other color property it is resolved against
     * the computed 'color' at HtmlComputedValuesFinish() time (via the
     * sColorCurrent sentinel).
     */
    if (0 == stricmp(zColor, "currentcolor")) {
        if (pCVar == &p->values.cColor) {
            HtmlColor **pInherit =
                (HtmlColor **)getInheritPointer(p, (unsigned char *)pCVar);
            if (!pInherit) return 1;
            cVal = *pInherit;
        } else {
            cVal = &sColorCurrent;
        }
        goto setcolor_out;
    }

    pEntry = Tcl_CreateHashEntry(&pTree->aColor, zColor, &newEntry);
    if (newEntry) {
        XColor *color;

        if (zColor[0] == '#' && strlen(zColor) == 4) {
	    /* Tk interprets a color value of "#ABC" as the same as "#A0B0C0".
             * But CSS implementations generally assume that it is equivalent
             * to "#AABBCC".
             */
	    char zBuf[8];
            zBuf[0] = '#';
            zBuf[1] = zColor[1]; zBuf[2] = zColor[1];
            zBuf[3] = zColor[2]; zBuf[4] = zColor[2];
            zBuf[5] = zColor[3]; zBuf[6] = zColor[3];
            zBuf[7] = '\0';
            color = Tk_GetColor(pTree->interp, pTree->tkwin, zBuf);
        } else {
            color = Tk_GetColor(pTree->interp, pTree->tkwin, zColor);
        }

        if (!color && strlen(zColor) <= 12) {
            /* Old versions of netscape used to support hex colors
             * without the '#' character (i.e. "FFF" is the same as
	     * "#FFF"). So naturally this has become a defacto standard, even
	     * though it is obviously wrong. At any rate, if Tk_GetColor()
	     * cannot parse the color-name as it stands, put a '#' character in
	     * front of it and give it another go.
             */
            char zBuf[14];
            sprintf(zBuf, "#%s", zColor);
            color = Tk_GetColor(pTree->interp, pTree->tkwin, zBuf);
        }

        if (color) {
            cVal = (HtmlColor *)HtmlAlloc(
                "HtmlColor", sizeof(HtmlColor)+strlen(zColor)+1
            );
            cVal->nRef = 0;
            cVal->xcolor = color;
            cVal->zColor = (char *)(&cVal[1]);
            strcpy(cVal->zColor, zColor);
            Tcl_SetHashValue(pEntry, cVal);
        } else {
            Tcl_DeleteHashEntry(pEntry);
            return 1;
        }
    } else {
        cVal = (HtmlColor *)Tcl_GetHashValue(pEntry);
    }

setcolor_out:
    assert(cVal || pProp->eType == CSS_CONST__TKHTML_NO_COLOR);
    if (cVal) {
        cVal->nRef++;
    }
    if (*pCVar) {
        decrementColorRef(pTree, *pCVar);
    }
    *pCVar = cVal;
    return 0;
}

static int 
propertyValuesSetCounterList(p, ppCL, eProp, pProp)
    HtmlComputedValuesCreator *p;
    HtmlCounterList **ppCL;
    int eProp;
    CssProperty *pProp;
{
    int nByte = 0;
    int nCounter = 0;
    int nCounter2 = 0;

    int ii;
    CssProperty **ap;

    HtmlCounterList *pRet;
    char *zOut;

    /* Property should always be a list. */
    if (pProp->eType != CSS_TYPE_LIST) return 1;
    ap = (CssProperty **)(pProp->v.p);

    /* Figure out the number of counters and the amount of space required
     * to store everything.
     */
    for (ii = 0; ap[ii]; ii++) {
        if (ap[ii]->eType == CSS_TYPE_RAW) {
            nByte += (strlen(ap[ii]->v.zVal) + 1);
            nCounter++;
        } else {
            return 1;
        }
        if (ap[ii + 1] && ap[ii + 1]->eType == CSS_TYPE_FLOAT) {
            ii++;
        }
    }

    nByte += sizeof(HtmlCounterList);
    nByte += nCounter * (sizeof(int *) + sizeof(char *));
   
    pRet = (HtmlCounterList *)HtmlAlloc("HtmlCounterList", nByte);
    pRet->nRef = 0;
    pRet->nCounter = nCounter;
    pRet->azCounter = (char **)&pRet[1];
    pRet->anValue = (int *)&pRet->azCounter[nCounter];
    zOut = (char *)&pRet->anValue[nCounter];

    for (ii = 0; ap[ii]; ii++) {
        int n; 
        assert(ap[ii]->eType == CSS_TYPE_RAW);
        n = (strlen(ap[ii]->v.zVal) + 1);
        memcpy(zOut, ap[ii]->v.zVal, n);
        pRet->azCounter[nCounter2] = zOut;
        zOut += n;
        if (ap[ii + 1] && ap[ii + 1]->eType == CSS_TYPE_FLOAT) {
            pRet->anValue[nCounter2] = INTEGER(ap[ii + 1]->v.rVal);
            ii++;
        } else if (eProp == CSS_PROPERTY_COUNTER_INCREMENT) {
            pRet->anValue[nCounter2] = 1;
        } else {
            pRet->anValue[nCounter2] = 0;
        }
        nCounter2++;
    }
    assert(nCounter2 == nCounter);

    *ppCL = pRet;
    return 0;
}

static void 
decrementCounterListRef(pCounterList)
    HtmlCounterList *pCounterList;
{
    HtmlFree(pCounterList);
}

/*
 *---------------------------------------------------------------------------
 *
 * propertyValuesSetLength --
 *
 *     This function attempts to interpret *pProp as a CSS <length>. A <length>
 *     is a numeric quantity with one of the following units:
 *
 *         em: font-size of the relevant font
 *         ex: x-height of the relevant font
 *         px: pixels
 *         in: inches
 *         cm: centimeters
 *         mm: millimeters
 *         pt: points
 *         pc: picas
 *
 *     If the widget mode is "quirks", then an integer without units is 
 *     considered to be in pixels. If the mode is "standards" or "almost
 *     standards", then a number without any units is a type mismatch for a
 *     length.
 *
 *     If *pProp is not a numeric quantity with one of the above units, 1 is
 *     returned and *pIVar is not written.  
 *
 *     If *pProp is an 'em' or 'ex' value, then *pIVar is set to the numeric
 *     value of the property * 100.0 and the em_mask bit in either p->em_mask
 *     or p->ex_mask is set. If an 'em' or 'ex' value is encountered but
 *     (em_mask==0), then 1 is returned and *pIVar is not written.
 *
 *     Note that unlike most of the other propertyValuesSetXXX() functions,
 *     this function does *not* handle the value 'inherit'. 
 *
 *
 * Results:  
 *     If successful, 0 is returned. If pProp cannot be parsed as a <length> 1
 *     is returned and *pIVar remains unmodified.
 *
 * Side effects:
 *     May set *pIVar, may modify p->em_mask or p->ex_mask.
 *
 *---------------------------------------------------------------------------
 */
static int 
propertyValuesSetLength(p, pIVal, em_mask, pProp, allowNegative)
    HtmlComputedValuesCreator *p;
    int *pIVal;
    HtmlPropMask em_mask;
    CssProperty *pProp;
    int allowNegative;
{
    int iVal;
    double rZoomedVal = pProp->v.rVal * p->pTree->options.zoom;
    switch (pProp->eType) {

        case CSS_TYPE_EM:
            if (em_mask == 0) return 1;
            iVal = (int)(pProp->v.rVal * 100.0);
            break;
        case CSS_TYPE_EX:
            if (em_mask == 0) return 1;
            iVal = (int)(pProp->v.rVal * 100.0);
            break;
        case CSS_TYPE_REM:
            /* Stored like 'em' (value * 100), converted against the
             * root element font at ComputedValuesFinish() time. */
            if (em_mask == 0) return 1;
            iVal = (int)(pProp->v.rVal * 100.0);
            break;

        /* Viewport units resolve against the window size right here
         * (no font dependency). A window resize triggers a restyle
         * whenever these units are in use - see isViewportUnitsSeen.
         * Note: no zoom scaling; 100vw is the viewport width, period.
         */
        case CSS_TYPE_VW:
        case CSS_TYPE_VH:
        case CSS_TYPE_VMIN:
        case CSS_TYPE_VMAX: {
            int vw, vh, ref;
            HtmlViewportSize(p->pTree, &vw, &vh);
            switch (pProp->eType) {
                case CSS_TYPE_VW:   ref = vw; break;
                case CSS_TYPE_VH:   ref = vh; break;
                case CSS_TYPE_VMIN: ref = MIN(vw, vh); break;
                default:            ref = MAX(vw, vh); break;
            }
            iVal = INTEGER(pProp->v.rVal * (double)ref / 100.0);
            break;
        }

        case CSS_TYPE_PX:
            iVal = INTEGER(rZoomedVal);
            break;

        case CSS_TYPE_PT:
            iVal = physicalToPixels(p, rZoomedVal, 'p');
            break;
        case CSS_TYPE_PC:
            iVal = physicalToPixels(p, rZoomedVal * 12.0, 'p');
            break;
        case CSS_TYPE_CENTIMETER:
            iVal = physicalToPixels(p, rZoomedVal, 'c');
            break;
        case CSS_TYPE_INCH:
            iVal = physicalToPixels(p, rZoomedVal, 'i');
            break;
        case CSS_TYPE_MILLIMETER:
            iVal = physicalToPixels(p, rZoomedVal, 'm');
            break;

        case CSS_TYPE_FLOAT: {
	    /* There are two cases where a unitless number is a legal
             * value for a CSS %length%. Other than the following, it 
             * is a type mismatch:
             *
             * 1. From section 4.3.2 of CSS 2.1: "After a zero length, 
             *    the unit identifier is optional.". 
             * 2. In quirks mode, no unit means pixels.
             */
            iVal = INTEGER(rZoomedVal);
            if (iVal && p->pTree->options.mode != HTML_MODE_QUIRKS) return 1;
            break;
        }

        default:
            return 1;
    }

    if (iVal < MAX_PIXELVAL || iVal >= 0 || allowNegative) {
        *pIVal = iVal;
        if (pProp->eType == CSS_TYPE_EM) {
            p->em_mask |= em_mask;
        } else if (pProp->eType == CSS_TYPE_EX) {
            p->ex_mask |= em_mask;
        } else if (pProp->eType == CSS_TYPE_REM) {
            p->rem_mask |= em_mask;
        }
    } else {
        return 1;
    }

    return 0;
}

/*
 *---------------------------------------------------------------------------
 *
 * propertyValuesSetLineHeight --
 *
 * Results: 
 *     0 if value is successfully set. 1 if the value of *pProp is not a valid
 *     a value for the 'line-height' property.
 *
 * Side effects:
 *
 *---------------------------------------------------------------------------
 */
static int
propertyValuesSetLineHeight(p, pProp)
    HtmlComputedValuesCreator *p;
    CssProperty *pProp;
{
    int rc = 1;

    switch (pProp->eType) {
        case CSS_CONST_INHERIT: {
            p->values.iLineHeight =
                HtmlNodeComputedValues(p->pParent)->iLineHeight;
            rc = 0;
            break;
        }
        case CSS_CONST_NORMAL: {
            /* p->values.iLineHeight = -100; */
            p->values.iLineHeight = PIXELVAL_NORMAL;
            rc = 0;
            break;
        }
        case CSS_TYPE_PERCENT: {
            int iVal = INTEGER(pProp->v.rVal);
            if (iVal > 0) {
                p->values.iLineHeight = iVal;
                p->em_mask |= PROP_MASK_LINE_HEIGHT;
                rc = 0;
            }
            break;
        }
        case CSS_TYPE_FLOAT: {
            double rVal = pProp->v.rVal;
            if (rVal > 0) {
                rc = 0;
                p->values.iLineHeight = (-100.0 * rVal);
            }
            break;
        }
        default: {
            /* Try to treat the property as a <length> */
            int i = p->values.iLineHeight;
            int *pIVal = &p->values.iLineHeight;
            rc = propertyValuesSetLength(p,pIVal,PROP_MASK_LINE_HEIGHT,pProp,0);
            if (*pIVal < 0) {
                rc = 1;
                *pIVal = i;
            }
            break;
        }
    }
    return rc;
}

/*
 *---------------------------------------------------------------------------
 *
 * propertyValuesSetImage --
 *
 * Results: 
 *     0 if value is successfully set. 1 if the value of *pProp is not a valid
 *     value for an image property.
 *
 * Side effects:
 *
 *---------------------------------------------------------------------------
 */
static int
propertyValuesSetImage(p, pImVar, pProp)
    HtmlComputedValuesCreator *p;
    HtmlImage2 **pImVar;
    CssProperty *pProp;
{
    HtmlImage2 *pNew = 0;
    const char *zUrl = 0;

    switch (pProp->eType) {
        case CSS_CONST_INHERIT: {
            unsigned char *v = (unsigned char *)pImVar;
            HtmlImage2 **pInherit = (HtmlImage2 **)getInheritPointer(p, v);
            *pImVar = *pInherit;
            HtmlImageRef(*pImVar);
            return 0;
        }

        case CSS_CONST_NONE:
            break;

        case CSS_TYPE_URL:
            zUrl = pProp->v.zVal;
            break;

        case CSS_TYPE_STRING:
        case CSS_TYPE_RAW:
            /* An unrecognized functional notation - e.g. CSS3
             * "linear-gradient(...)" or vendor-prefixed variants - ends
             * up here as a raw string. Treating it as an image URL both
             * causes a bogus image fetch and, worse, marks the property
             * as successfully set, which blocks the cascade from falling
             * back to an earlier valid declaration. Reject such values.
             * (attr() values are resolved before this point, so a '('
             * here can only come from an unsupported function.)
             */
            if (strchr(pProp->v.zVal, '(')) return 1;
            zUrl = pProp->v.zVal;
            break;

        default:
            return 1;
    }

    if (zUrl) {
        pNew = HtmlImageServerGet(p->pTree->pImageServer, zUrl);
    }
    if (*pImVar) {
        HtmlImageFree(*pImVar);
    }
    *pImVar = pNew;
    return 0;
}

/*
 *---------------------------------------------------------------------------
 *
 * propertyValuesSetVerticalAlign --
 *
 * Results: 
 *     0 if value is successfully set. 1 if the value of *pProp is not a valid
 *     a value for the 'vertical-align' property.
 *
 * Side effects:
 *
 *---------------------------------------------------------------------------
 */
static int
propertyValuesSetVerticalAlign(p, pProp)
    HtmlComputedValuesCreator *p;
    CssProperty *pProp;
{
    static const HtmlPropMask MASK = PROP_MASK_VERTICAL_ALIGN;
    int rc = 0;

    switch (pProp->eType) {
        case CSS_CONST_INHERIT: {
            HtmlNode *pParent = p->pParent;
            HtmlComputedValues *pPV;

            pPV = HtmlNodeComputedValues(pParent);
            assert(pPV);

            p->values.iVerticalAlign = pPV->iVerticalAlign;
            p->values.eVerticalAlign = pPV->eVerticalAlign;

            p->eVerticalAlignPercent = 0;
            p->em_mask &= (~MASK);
            p->ex_mask &= (~MASK);
            p->rem_mask &= (~MASK);

            break;
        }

        case CSS_CONST_BASELINE:
        case CSS_CONST_SUB:
        case CSS_CONST_SUPER:
        case CSS_CONST_TOP:
        case CSS_CONST_TEXT_TOP:
        case CSS_CONST_MIDDLE:
        case CSS_CONST_BOTTOM:
        case CSS_CONST_TEXT_BOTTOM:
            p->values.mask &= (~MASK);
            p->values.eVerticalAlign = pProp->eType;
            p->values.iVerticalAlign = 0;

            p->eVerticalAlignPercent = 0;
            p->em_mask &= (~MASK);
            p->ex_mask &= (~MASK);
            p->rem_mask &= (~MASK);
            break;

        case CSS_TYPE_PERCENT: {
            p->values.mask |= MASK;
            p->values.iVerticalAlign = INTEGER(100.0 * pProp->v.rVal);
            p->values.eVerticalAlign = 0;

            p->eVerticalAlignPercent = 1;
            p->em_mask &= (~MASK);
            p->ex_mask &= (~MASK);
            p->rem_mask &= (~MASK);
            break;
        }

        default: {
            /* Try to treat the property as a <length> */
            int *pIVal = &p->values.iVerticalAlign;
            rc = propertyValuesSetLength(p, pIVal, MASK, pProp, 1);
            if (rc == 0) {
                p->values.mask |= MASK;
                p->eVerticalAlignPercent = 0;
                p->values.eVerticalAlign = 0;
            }
            break;
        }
    }

    return rc;
}

/*
 *---------------------------------------------------------------------------
 *
 * propertyValuesSetSize --
 *
 * Results: 
 *     0 if *pIVar is set correctly. If pProp cannot be parsed as a size,
 *     1 is returned and *pIVar remains unmodified.
 *
 * Side effects:
 *     May set *pIVar and set or clear bits in various *p masks.
 *
 *---------------------------------------------------------------------------
 */
static int 
propertyValuesSetSize(p, pIVal, p_mask, pProp, allow_mask)
    HtmlComputedValuesCreator *p;
    int *pIVal;
    HtmlPropMask p_mask;
    CssProperty *pProp;
    unsigned int allow_mask;
{
    assert(p_mask != 0);

    /* Clear the bits in the inherit and percent masks for this property */
    p->values.mask &= ~p_mask;
    p->values.calcmask &= ~p_mask;
    p->em_mask &= ~p_mask;
    p->ex_mask &= ~p_mask;
    p->rem_mask &= ~p_mask;

    switch (pProp->eType) {

        /* TODO Percentages are still stored as integers - this is wrong */
        case CSS_TYPE_PERCENT: {
            int iVal = INTEGER(pProp->v.rVal * 100.0);
            if (
                (allow_mask & SZ_PERCENT) &&
                (iVal >= 0 || allow_mask & SZ_NEGATIVE)
            ) {
                p->values.mask |= p_mask;
                *pIVal = iVal;
                return 0;
            }
            return 1;
        }

        /* calc() percentage + pixel pair (stage 2). The sign of the
         * resolved value depends on the containing block, so the
         * SZ_NEGATIVE check cannot run here; consumers already clamp
         * out-of-range used values. The pixel half is zoom-scaled
         * like any other pixel length. */
        case CSS_TYPE_CALCPCT: {
            int iPacked = (int)pProp->v.rVal;
            int iPcnt = HTML_CALCPCT_PCNT(iPacked);
            int iPx = HTML_CALCPCT_PX(iPacked);
            if (0 == (allow_mask & SZ_PERCENT)) return 1;
            iPx = INTEGER((double)iPx * p->pTree->options.zoom);
            if (iPx > 32767 || iPx < -32767) return 1;
            p->values.mask |= p_mask;
            p->values.calcmask |= p_mask;
            *pIVal = HTML_CALCPCT_PACK(iPcnt, iPx);
            return 0;
        }

        case CSS_CONST_INHERIT:
            if (allow_mask & SZ_INHERIT) {
                HtmlNode *pParent = p->pParent;
                int *pInherit = (int *)getInheritPointer(p, pIVal);
                assert(pInherit);
                assert(pParent);

                *pIVal = *pInherit;
                p->values.mask |=
                    (HtmlNodeComputedValues(pParent)->mask & p_mask);
                p->values.calcmask |=
                    (HtmlNodeComputedValues(pParent)->calcmask & p_mask);
                return 0;
            }
            return 1;

        case CSS_CONST_AUTO:
            if (allow_mask & SZ_AUTO) {
                *pIVal = PIXELVAL_AUTO;
                return 0;
            }
            return 1;

        case CSS_CONST_NONE:
            if (allow_mask & SZ_NONE) {
                *pIVal = PIXELVAL_NONE;
                return 0;
            }
            return 1;

        case CSS_CONST_NORMAL:
            if (allow_mask & SZ_NORMAL) {
                *pIVal = PIXELVAL_NONE;
                return 0;
            }
            return 1;

        case CSS_TYPE_FLOAT: {
#if 0
            if (iVal >= 0 || allow_mask & SZ_NEGATIVE) {
                *pIVal = iVal;
                return 0;
            }
            return 1;
#endif
        }

        default:
            return propertyValuesSetLength(
                p, pIVal, p_mask, pProp, allow_mask & SZ_NEGATIVE);
    }
}


/*
 *---------------------------------------------------------------------------
 *
 * propertyValuesSetBorderWidth --
 *
 *     pIVal points to an integer to store the value of a 'border-width-xxx'
 *     property in pixels in (i.e. HtmlComputedValues.border.iTop). This
 *     function attempts to interpret *pProp as a <border-width> and writes the
 *     number of pixels to render the border as to *pIVal.
 *
 *     Border-widths are a little different from properties dealt with by
 *     SetSize() in that they may not expressed as percentages. Hence they can
 *     be resolved to an integer number of pixels during the styler phase (i.e.
 *     now).
 *
 * Results:  
 *     If successful, 0 is returned. If pProp cannot be parsed as a
 *     border-width, 1 is returned and *pIVar remains unmodified.
 *
 * Side effects:
 *     May set *pIVar.
 *
 *---------------------------------------------------------------------------
 */
static int 
propertyValuesSetBorderWidth(p, pIVal, em_mask, pProp)
    HtmlComputedValuesCreator *p;
    int *pIVal;
    HtmlPropMask em_mask;
    CssProperty *pProp;
{
    int eType = pProp->eType;

    /* Check for one of the keywords "thin", "medium" and "thick". TODO: We
     * should use some kind of table here, rather than constant values.
     *
     * Also handle "inherit" seperately here too.
     */
    switch (eType) {
        case CSS_CONST_INHERIT: {
            int *pInherit = (int *)getInheritPointer(p, (unsigned char*)pIVal);
            if (pInherit) {
                *pIVal = *pInherit;
            }
            return 0;
        }
        case CSS_CONST_THIN:
            *pIVal = INTEGER(1.0 * p->pTree->options.zoom);
            return 0;
        case CSS_CONST_MEDIUM:
            *pIVal = INTEGER(2.0 * p->pTree->options.zoom);
            return 0;
        case CSS_CONST_THICK:
            *pIVal = INTEGER(4.0 * p->pTree->options.zoom);
            return 0;
        case CSS_TYPE_FLOAT:
            *pIVal = INTEGER(pProp->v.rVal * p->pTree->options.zoom);
            return 0;
    }

    /* If it is not one of the above keywords, then the border-width may
     * be expressed as a CSS <length>.
     */
    if (0 == propertyValuesSetLength(p, pIVal, em_mask, pProp, 0)) {
        return 0;
    }

    /* Not one of the keywords or a length -> type-mismatch error */
    return 1;
}

/*
 *---------------------------------------------------------------------------
 *
 * propertyValuesSetBoxShadow --
 *
 *     Parse a 'box-shadow' value: a single outer shadow of the form
 *
 *         <x-offset> <y-offset> [<blur> [<spread>]] || <color>
 *
 *     with the color on either side of the lengths. The blur radius
 *     is parsed but rendered sharp (no per-pixel convolution - see
 *     roadmap.md). Unsupported forms - 'inset', comma-separated
 *     shadow lists, non-absolute lengths - are a type mismatch, so
 *     the declaration is invalidated and the cascade falls back.
 *     An omitted color means 'currentColor', per spec.
 *
 * Results:
 *     0 if the value is successfully set, 1 on type mismatch.
 *
 *---------------------------------------------------------------------------
 */
static int
propertyValuesSetBoxShadow(p, pProp)
    HtmlComputedValuesCreator *p;
    CssProperty *pProp;
{
    const char *zText;
    const char *z;
    const char *zEnd;
    int aLen[4];
    int nLen = 0;
    CssProperty *pColor = 0;
    int rc = 1;

    switch (pProp->eType) {
        case CSS_CONST_NONE:
            /* The prototype state is already "no shadow"; this only
             * matters when overriding an inherited value. */
            if (p->values.cBoxShadowColor) {
                decrementColorRef(p->pTree, p->values.cBoxShadowColor);
                p->values.cBoxShadowColor = 0;
            }
            p->values.iBoxShadowX = 0;
            p->values.iBoxShadowY = 0;
            p->values.iBoxShadowSpread = 0;
            return 0;

        case CSS_CONST_INHERIT: {
            HtmlComputedValues *pPV = HtmlNodeComputedValues(p->pParent);
            if (pPV) {
                p->values.iBoxShadowX = pPV->iBoxShadowX;
                p->values.iBoxShadowY = pPV->iBoxShadowY;
                p->values.iBoxShadowSpread = pPV->iBoxShadowSpread;
                p->values.cBoxShadowColor = pPV->cBoxShadowColor;
                if (p->values.cBoxShadowColor) {
                    p->values.cBoxShadowColor->nRef++;
                }
            }
            return 0;
        }
    }

    zText = HtmlCssPropertyGetString(pProp);
    if (!zText) return 1;

    /* A top-level comma means a list of shadows: unsupported. Commas
     * inside function parentheses (rgba(...)) are fine. */
    {
        const char *zScan;
        int nParen = 0;
        for (zScan = zText; *zScan; zScan++) {
            if (*zScan == '(') nParen++;
            else if (*zScan == ')') nParen--;
            else if (*zScan == ',' && nParen == 0) return 1;
        }
    }

    z = zText;
    zEnd = z + strlen(zText);
    while (z) {
        int n;
        z = HtmlCssGetNextListItem(z, zEnd - z, &n);
        if (z) {
            CssProperty *pItem = HtmlCssStringToProperty(z, n);
            int iVal;
            if (
                nLen < 4 && pItem->eType != CSS_TYPE_RAW &&
                0 == propertyValuesSetLength(p, &iVal, 0, pItem, 1)
            ) {
                aLen[nLen++] = iVal;
                HtmlFree(pItem);
            } else if (pItem->eType == CSS_CONST_INSET) {
                HtmlFree(pItem);
                goto shadow_out;               /* inset: unsupported */
            } else if (!pColor) {
                pColor = pItem;                /* Color candidate */
            } else {
                HtmlFree(pItem);
                goto shadow_out;
            }
            z += n;
        }
    }

    if (nLen < 2) goto shadow_out;

    if (!pColor) {
        pColor = HtmlCssStringToProperty("currentColor", -1);
    }
    if (propertyValuesSetColor(p, &p->values.cBoxShadowColor, pColor)) {
        goto shadow_out;
    }

    p->values.iBoxShadowX = aLen[0];
    p->values.iBoxShadowY = aLen[1];
    /* aLen[2] is the blur radius: parsed, rendered sharp. */
    p->values.iBoxShadowSpread = (nLen > 3) ? aLen[3] : 0;
    rc = 0;

shadow_out:
    if (pColor) HtmlFree(pColor);
    return rc;
}

static Tcl_Obj *
propertyValuesObjBoxShadow(p)
    HtmlComputedValues *p;
{
    char zBuf[128];
    if (!p->cBoxShadowColor) {
        return Tcl_NewStringObj("none", -1);
    }
    sprintf(zBuf, "%dpx %dpx 0px %dpx %s",
        p->iBoxShadowX, p->iBoxShadowY, p->iBoxShadowSpread,
        p->cBoxShadowColor->zColor ? p->cBoxShadowColor->zColor : "?");
    return Tcl_NewStringObj(zBuf, -1);
}

/*
 *---------------------------------------------------------------------------
 *
 * propertyValuesSetBackgroundSize --
 *
 *     Parse a 'background-size' value:
 *
 *         auto | cover | contain | [<length>|<pct>|auto]{1,2}
 *
 *     Lengths must be absolute (an em value invalidates the
 *     declaration and the cascade falls back); percentages resolve
 *     against the background positioning area at paint time. Note
 *     that the "/ <size>" notation inside the 'background' shorthand
 *     is NOT parsed - only the standalone property works.
 *
 * Results:
 *     0 if the value is successfully set, 1 on type mismatch.
 *
 *---------------------------------------------------------------------------
 */
static int
backgroundSizeComponent(p, pItem, piVal, p_mask)
    HtmlComputedValuesCreator *p;
    CssProperty *pItem;
    int *piVal;
    HtmlPropMask p_mask;
{
    p->values.mask &= ~p_mask;
    if (pItem->eType == CSS_CONST_AUTO) {
        *piVal = PIXELVAL_AUTO;
        return 0;
    }
    if (pItem->eType == CSS_TYPE_PERCENT) {
        int iVal = INTEGER(pItem->v.rVal * 100.0);
        if (iVal < 0) return 1;
        *piVal = iVal;
        p->values.mask |= p_mask;
        return 0;
    }
    if (0 == propertyValuesSetLength(p, piVal, 0, pItem, 0)) {
        return (*piVal < 0) ? 1 : 0;
    }
    return 1;
}

static int
propertyValuesSetBackgroundSize(p, pProp)
    HtmlComputedValuesCreator *p;
    CssProperty *pProp;
{
    const char *zText;
    const char *z;
    const char *zEnd;
    CssProperty *apItem[3];
    int nItem = 0;
    int ii;
    int rc = 1;

    switch (pProp->eType) {
        case CSS_CONST_AUTO:
        case CSS_CONST_COVER:
        case CSS_CONST_CONTAIN:
            p->values.eBackgroundSize = pProp->eType;
            p->values.mask &= ~PROP_MASK_BACKGROUND_SIZE_X;
            p->values.mask &= ~PROP_MASK_BACKGROUND_SIZE_Y;
            return 0;

        case CSS_CONST_INHERIT: {
            HtmlComputedValues *pPV = HtmlNodeComputedValues(p->pParent);
            if (pPV) {
                p->values.eBackgroundSize = pPV->eBackgroundSize;
                p->values.iBackgroundSizeX = pPV->iBackgroundSizeX;
                p->values.iBackgroundSizeY = pPV->iBackgroundSizeY;
                p->values.mask &= ~PROP_MASK_BACKGROUND_SIZE_X;
                p->values.mask &= ~PROP_MASK_BACKGROUND_SIZE_Y;
                p->values.mask |= (pPV->mask & (
                    PROP_MASK_BACKGROUND_SIZE_X|PROP_MASK_BACKGROUND_SIZE_Y
                ));
            }
            return 0;
        }
    }

    /* A single length/percentage arrives as a typed property; a pair
     * arrives as the raw declaration text. Collect 1-2 items. */
    if (pProp->eType != CSS_TYPE_RAW && pProp->eType != CSS_TYPE_STRING) {
        apItem[nItem++] = pProp;
    } else {
        zText = HtmlCssPropertyGetString(pProp);
        if (!zText) return 1;
        z = zText;
        zEnd = z + strlen(zText);
        while (z) {
            int n;
            z = HtmlCssGetNextListItem(z, zEnd - z, &n);
            if (z) {
                if (nItem >= 3) return 1;
                apItem[nItem++] = HtmlCssStringToProperty(z, n);
                z += n;
            }
        }
    }

    if (nItem >= 1 && nItem <= 2) {
        int iX, iY = PIXELVAL_AUTO;
        HtmlPropMask savedMask = p->values.mask;
        if (
            0 == backgroundSizeComponent(p, apItem[0], &iX,
                PROP_MASK_BACKGROUND_SIZE_X) &&
            (nItem < 2 ||
             0 == backgroundSizeComponent(p, apItem[1], &iY,
                PROP_MASK_BACKGROUND_SIZE_Y))
        ) {
            p->values.eBackgroundSize = 0;    /* explicit dimensions */
            p->values.iBackgroundSizeX = iX;
            p->values.iBackgroundSizeY = iY;
            if (nItem < 2) {
                p->values.mask &= ~PROP_MASK_BACKGROUND_SIZE_Y;
            }
            rc = 0;
        } else {
            p->values.mask = savedMask;       /* Roll back mask bits */
        }
    }

    /* Free any items allocated from the raw text (apItem[0] may be
     * the caller's property when it arrived as a single token) */
    for (ii = 0; ii < nItem; ii++) {
        if (apItem[ii] != pProp) HtmlFree(apItem[ii]);
    }
    return rc;
}

static Tcl_Obj *
propertyValuesObjBackgroundSize(p)
    HtmlComputedValues *p;
{
    char zBuf[128];
    char zX[32], zY[32];
    switch (p->eBackgroundSize) {
        case CSS_CONST_COVER:   return Tcl_NewStringObj("cover", -1);
        case CSS_CONST_CONTAIN: return Tcl_NewStringObj("contain", -1);
        case CSS_CONST_AUTO:    return Tcl_NewStringObj("auto", -1);
    }
    if (p->iBackgroundSizeX == PIXELVAL_AUTO) {
        sprintf(zX, "auto");
    } else if (p->mask & PROP_MASK_BACKGROUND_SIZE_X) {
        sprintf(zX, "%.12g%%", ((double)p->iBackgroundSizeX) / 100.0);
    } else {
        sprintf(zX, "%dpx", p->iBackgroundSizeX);
    }
    if (p->iBackgroundSizeY == PIXELVAL_AUTO) {
        sprintf(zY, "auto");
    } else if (p->mask & PROP_MASK_BACKGROUND_SIZE_Y) {
        sprintf(zY, "%.12g%%", ((double)p->iBackgroundSizeY) / 100.0);
    } else {
        sprintf(zY, "%dpx", p->iBackgroundSizeY);
    }
    sprintf(zBuf, "%s %s", zX, zY);
    return Tcl_NewStringObj(zBuf, -1);
}

/*
 *---------------------------------------------------------------------------
 *
 * decrementGridTrackListRef --
 *
 *     Decrement the reference count of a grid track list (may be
 *     NULL), freeing it when the count reaches zero. Track lists are
 *     shared the same way as HtmlColor: an "inherit" copies the
 *     parent's pointer and increments nRef; HtmlComputedValuesFinish()
 *     (the existing-entry case) and HtmlComputedValuesRelease()
 *     decrement.
 *
 *---------------------------------------------------------------------------
 */
static void
decrementGridTrackListRef(pList)
    HtmlGridTrackList *pList;
{
    if (pList) {
        pList->nRef--;
        assert(pList->nRef >= 0);
        if (pList->nRef == 0) {
            HtmlFree(pList);
        }
    }
}

/*
 *---------------------------------------------------------------------------
 *
 * gridParseTrackItem --
 * gridParseRepeat --
 *
 *     Parse one item of a <track-list> into aTrack[*pnTrack] (and
 *     advance *pnTrack). An item is one of
 *
 *         auto | <length> | <percentage> | <number>fr | repeat(N, ...)
 *
 *     Lengths must be absolute or viewport units (an em track makes
 *     the declaration invalid, and the cascade falls back - the usual
 *     degradation rule). repeat() is expanded on the spot; nesting a
 *     repeat() inside another is invalid. minmax(), auto-fill and
 *     auto-fit are stage B (roadmap.md) - they parse as failures, so
 *     a track list using them falls back wholesale.
 *
 * Results:
 *     0 on success, 1 on a parse failure (the caller abandons the
 *     whole declaration; nothing has been allocated).
 *
 *---------------------------------------------------------------------------
 */
static int gridParseRepeat(
    HtmlComputedValuesCreator *, const char *, int, HtmlGridTrack *, int *);

static int
gridParseTrackItem(p, pItem, aTrack, pnTrack, mayRepeat)
    HtmlComputedValuesCreator *p;
    CssProperty *pItem;
    HtmlGridTrack *aTrack;       /* Out: array of GRID_MAX_TRACKS */
    int *pnTrack;                /* IN/OUT: entries of aTrack[] used */
    int mayRepeat;               /* True to accept repeat(N, ...) */
{
    HtmlGridTrack *pTrack;
    int iVal;

    if (*pnTrack >= GRID_MAX_TRACKS) return 1;
    pTrack = &aTrack[*pnTrack];

    if (pItem->eType == CSS_CONST_AUTO) {
        pTrack->eType = GRID_TRACK_AUTO;
        pTrack->iValue = 0;
        (*pnTrack)++;
        return 0;
    }
    if (pItem->eType == CSS_TYPE_PERCENT) {
        iVal = INTEGER(pItem->v.rVal * 100.0);
        if (iVal < 0) return 1;
        pTrack->eType = GRID_TRACK_PCT;
        pTrack->iValue = iVal;
        (*pnTrack)++;
        return 0;
    }
    if (pItem->eType == CSS_TYPE_RAW || pItem->eType == CSS_TYPE_STRING) {
        const char *z = pItem->v.zVal;
        int n = strlen(z);
        char *zEnd = 0;
        double rVal = strtod(z, &zEnd);

        /* <number>fr */
        if (
            zEnd != z && (zEnd + 2 == z + n) && 0 == strnicmp(zEnd, "fr", 2)
        ) {
            if (rVal < 0.0) return 1;
            pTrack->eType = GRID_TRACK_FR;
            pTrack->iValue = INTEGER(rVal * 100.0);
            (*pnTrack)++;
            return 0;
        }

        /* repeat(N, <track-list>) */
        if (
            mayRepeat && n > 8 && z[n - 1] == ')' &&
            0 == strnicmp(z, "repeat(", 7)
        ) {
            return gridParseRepeat(p, &z[7], n - 8, aTrack, pnTrack);
        }
        return 1;
    }

    /* An absolute or viewport-unit length */
    if (0 == propertyValuesSetLength(p, &iVal, 0, pItem, 0)) {
        if (iVal < 0) return 1;
        pTrack->eType = GRID_TRACK_PX;
        pTrack->iValue = iVal;
        (*pnTrack)++;
        return 0;
    }
    return 1;
}

static int
gridParseRepeat(p, z, n, aTrack, pnTrack)
    HtmlComputedValuesCreator *p;
    const char *z;               /* Text between the parens of repeat() */
    int n;
    HtmlGridTrack *aTrack;
    int *pnTrack;
{
    HtmlGridTrack aUnit[GRID_MAX_TRACKS];
    int nUnit = 0;
    int nCount;
    int ii, jj;
    const char *zEnd = z + n;
    const char *zComma;
    const char *zList;

    /* Split "N , <track-list>" at the first comma. The repetition
     * count must be a positive integer (auto-fill/auto-fit are not
     * supported - stage B). */
    for (zComma = z; zComma < zEnd && *zComma != ','; zComma++);
    if (zComma >= zEnd) return 1;
    {
        char *zNumEnd = 0;
        double rCount = strtod(z, &zNumEnd);
        if (zNumEnd == z) return 1;
        while (zNumEnd < zComma && isspace((unsigned char)*zNumEnd)) {
            zNumEnd++;
        }
        if (zNumEnd != zComma) return 1;
        if (rCount < 1.0 || rCount > (double)GRID_MAX_TRACKS) return 1;
        nCount = (int)rCount;
        if ((double)nCount != rCount) return 1;
    }

    zList = zComma + 1;
    while (zList) {
        int nItem;
        zList = HtmlCssGetNextListItem(zList, zEnd - zList, &nItem);
        if (zList) {
            CssProperty *pItem = HtmlCssStringToProperty(zList, nItem);
            int rc = gridParseTrackItem(p, pItem, aUnit, &nUnit, 0);
            HtmlFree(pItem);
            if (rc) return 1;
            zList += nItem;
        }
    }
    if (nUnit == 0) return 1;

    for (ii = 0; ii < nCount; ii++) {
        for (jj = 0; jj < nUnit; jj++) {
            if (*pnTrack >= GRID_MAX_TRACKS) return 1;
            aTrack[(*pnTrack)++] = aUnit[jj];
        }
    }
    return 0;
}

/*
 *---------------------------------------------------------------------------
 *
 * propertyValuesSetGridTemplate --
 *
 *     Parse a 'grid-template-columns' or 'grid-template-rows' value
 *     (a whitespace separated <track-list>, "none", or "inherit")
 *     into a freshly allocated HtmlGridTrackList stored at *ppList.
 *
 * Results:
 *     0 if the value is successfully set, 1 on type mismatch.
 *
 *---------------------------------------------------------------------------
 */
static int
propertyValuesSetGridTemplate(p, ppList, pProp)
    HtmlComputedValuesCreator *p;
    HtmlGridTrackList **ppList;      /* Points into p->values */
    CssProperty *pProp;
{
    HtmlGridTrack aTrack[GRID_MAX_TRACKS];
    int nTrack = 0;
    HtmlGridTrackList *pList;
    int nByte;

    switch (pProp->eType) {
        case CSS_CONST_NONE:
            decrementGridTrackListRef(*ppList);
            *ppList = 0;
            return 0;

        case CSS_CONST_INHERIT: {
            HtmlComputedValues *pPV = HtmlNodeComputedValues(p->pParent);
            if (pPV) {
                size_t iOff = (char *)ppList - (char *)&p->values;
                HtmlGridTrackList *pParentList =
                    *(HtmlGridTrackList **)((char *)pPV + iOff);
                decrementGridTrackListRef(*ppList);
                *ppList = pParentList;
                if (*ppList) (*ppList)->nRef++;
            }
            return 0;
        }
    }

    if (pProp->eType == CSS_TYPE_RAW || pProp->eType == CSS_TYPE_STRING) {
        /* A multi-item track list (or a single fr/repeat item) */
        const char *zText = HtmlCssPropertyGetString(pProp);
        const char *z;
        const char *zEnd;
        if (!zText) return 1;
        z = zText;
        zEnd = z + strlen(zText);
        while (z) {
            int n;
            z = HtmlCssGetNextListItem(z, zEnd - z, &n);
            if (z) {
                CssProperty *pItem = HtmlCssStringToProperty(z, n);
                int rc = gridParseTrackItem(p, pItem, aTrack, &nTrack, 1);
                HtmlFree(pItem);
                if (rc) return 1;
                z += n;
            }
        }
    } else {
        /* A single typed item (e.g. "100px", "50%", "auto") */
        if (gridParseTrackItem(p, pProp, aTrack, &nTrack, 0)) return 1;
    }
    if (nTrack == 0) return 1;

    nByte = sizeof(HtmlGridTrackList) + (nTrack - 1) * sizeof(HtmlGridTrack);
    pList = (HtmlGridTrackList *)HtmlAlloc("HtmlGridTrackList", nByte);
    pList->nRef = 1;
    pList->nTrack = nTrack;
    memcpy(pList->aTrack, aTrack, nTrack * sizeof(HtmlGridTrack));
    decrementGridTrackListRef(*ppList);
    *ppList = pList;
    return 0;
}

static int
propertyValuesSetGridTemplateColumns(p, pProp)
    HtmlComputedValuesCreator *p;
    CssProperty *pProp;
{
    return propertyValuesSetGridTemplate(p, &p->values.pGridColumns, pProp);
}

static int
propertyValuesSetGridTemplateRows(p, pProp)
    HtmlComputedValuesCreator *p;
    CssProperty *pProp;
{
    return propertyValuesSetGridTemplate(p, &p->values.pGridRows, pProp);
}

static Tcl_Obj *
propertyValuesObjGridTemplate(pList)
    HtmlGridTrackList *pList;
{
    Tcl_Obj *pRet;
    int ii;
    if (!pList) {
        return Tcl_NewStringObj("none", -1);
    }
    pRet = Tcl_NewStringObj("", 0);
    for (ii = 0; ii < pList->nTrack; ii++) {
        HtmlGridTrack *pTrack = &pList->aTrack[ii];
        char zBuf[64];
        switch (pTrack->eType) {
            case GRID_TRACK_PX:
                sprintf(zBuf, "%dpx", pTrack->iValue);
                break;
            case GRID_TRACK_PCT:
                sprintf(zBuf, "%.12g%%", ((double)pTrack->iValue) / 100.0);
                break;
            case GRID_TRACK_FR:
                sprintf(zBuf, "%.12gfr", ((double)pTrack->iValue) / 100.0);
                break;
            default:
                sprintf(zBuf, "auto");
                break;
        }
        if (ii > 0) Tcl_AppendToObj(pRet, " ", 1);
        Tcl_AppendToObj(pRet, zBuf, -1);
    }
    return pRet;
}

static Tcl_Obj *
propertyValuesObjGridTemplateColumns(p)
    HtmlComputedValues *p;
{
    return propertyValuesObjGridTemplate(p->pGridColumns);
}

static Tcl_Obj *
propertyValuesObjGridTemplateRows(p)
    HtmlComputedValues *p;
{
    return propertyValuesObjGridTemplate(p->pGridRows);
}

/*
 *---------------------------------------------------------------------------
 *
 * propertyValuesSetGridPlacement --
 *
 *     Parse a 'grid-row-start', 'grid-row-end', 'grid-column-start'
 *     or 'grid-column-end' value:
 *
 *         auto | <integer> | span <integer>
 *
 *     into the encoding described next to the GRID_LINE_* macros in
 *     htmlprop.h. Named grid lines ("span" with a <custom-ident>, or
 *     a bare ident) are not supported: they make the declaration
 *     invalid, so the cascade falls back.
 *
 * Results:
 *     0 if the value is successfully set, 1 on type mismatch.
 *
 *---------------------------------------------------------------------------
 */
static int
propertyValuesSetGridPlacement(p, piVal, pProp)
    HtmlComputedValuesCreator *p;
    int *piVal;                  /* Points into p->values */
    CssProperty *pProp;
{
    switch (pProp->eType) {
        case CSS_CONST_AUTO:
            *piVal = GRID_LINE_AUTO;
            return 0;

        case CSS_CONST_INHERIT: {
            HtmlComputedValues *pPV = HtmlNodeComputedValues(p->pParent);
            if (pPV) {
                size_t iOff = (char *)piVal - (char *)&p->values;
                *piVal = *(int *)((char *)pPV + iOff);
            }
            return 0;
        }
    }

    if (pProp->eType == CSS_TYPE_FLOAT) {
        double rVal = pProp->v.rVal;
        int iLine = (int)rVal;
        if (
            (double)iLine != rVal || iLine == 0 ||
            iLine > GRID_LINE_MAX || iLine < -GRID_LINE_MAX
        ) {
            return 1;
        }
        *piVal = iLine;
        return 0;
    }

    if (pProp->eType == CSS_TYPE_RAW) {
        /* "span <integer>" (two tokens arrive as raw text). Insist on
         * whitespace after "span" so a custom-ident like "span2" is
         * not misread as a span. */
        const char *z = pProp->v.zVal;
        if (0 == strnicmp(z, "span", 4) && isspace((unsigned char)z[4])) {
            char *zEnd = 0;
            long nSpan = strtol(&z[4], &zEnd, 10);
            if (zEnd == &z[4]) return 1;
            while (isspace((unsigned char)*zEnd)) zEnd++;
            if (*zEnd) return 1;
            if (nSpan < 1 || nSpan > GRID_LINE_MAX) return 1;
            *piVal = GRID_SPAN_BASE + (int)nSpan;
            return 0;
        }
        return 1;
    }
    return 1;
}

static int
propertyValuesSetGridColumnStart(p, pProp)
    HtmlComputedValuesCreator *p;
    CssProperty *pProp;
{
    return propertyValuesSetGridPlacement(
        p, &p->values.iGridColumnStart, pProp);
}

static int
propertyValuesSetGridColumnEnd(p, pProp)
    HtmlComputedValuesCreator *p;
    CssProperty *pProp;
{
    return propertyValuesSetGridPlacement(p, &p->values.iGridColumnEnd, pProp);
}

static int
propertyValuesSetGridRowStart(p, pProp)
    HtmlComputedValuesCreator *p;
    CssProperty *pProp;
{
    return propertyValuesSetGridPlacement(p, &p->values.iGridRowStart, pProp);
}

static int
propertyValuesSetGridRowEnd(p, pProp)
    HtmlComputedValuesCreator *p;
    CssProperty *pProp;
{
    return propertyValuesSetGridPlacement(p, &p->values.iGridRowEnd, pProp);
}

static Tcl_Obj *
propertyValuesObjGridPlacement(iVal)
    int iVal;
{
    char zBuf[32];
    if (iVal == GRID_LINE_AUTO) {
        return Tcl_NewStringObj("auto", -1);
    }
    if (GRID_IS_SPAN(iVal)) {
        sprintf(zBuf, "span %d", GRID_SPAN_OF(iVal));
    } else {
        sprintf(zBuf, "%d", iVal);
    }
    return Tcl_NewStringObj(zBuf, -1);
}

static Tcl_Obj *
propertyValuesObjGridColumnStart(p)
    HtmlComputedValues *p;
{
    return propertyValuesObjGridPlacement(p->iGridColumnStart);
}

static Tcl_Obj *
propertyValuesObjGridColumnEnd(p)
    HtmlComputedValues *p;
{
    return propertyValuesObjGridPlacement(p->iGridColumnEnd);
}

static Tcl_Obj *
propertyValuesObjGridRowStart(p)
    HtmlComputedValues *p;
{
    return propertyValuesObjGridPlacement(p->iGridRowStart);
}

static Tcl_Obj *
propertyValuesObjGridRowEnd(p)
    HtmlComputedValues *p;
{
    return propertyValuesObjGridPlacement(p->iGridRowEnd);
}

/*
 *---------------------------------------------------------------------------
 *
 * getPrototypeCreator --
 *   
 *     This function returns a pointer to an HtmlComputedValuesCreator
 *     structure filled in with default values for each property. If there
 *     is no parent node, then this structure contains the property
 *     values for a node before considering any style rules.
 *
 *     If there is a parent node, then only the first *piCopyBytes bytes
 *     of this structure should be copied to a new node. The other values
 *     are inherited by default and should be copied from the parent node.
 *     The bits in *pMask should be the only ones copied from the mask
 *     of the returned Creator structure in this case.
 *
 * Results:
 *     None.
 *
 * Side effects:
 *
 *---------------------------------------------------------------------------
 */
static HtmlComputedValuesCreator *
getPrototypeCreator(pTree, pMask, piCopyBytes)
    HtmlTree *pTree;
    HtmlPropMask *pMask;
    int *piCopyBytes;
{
    static HtmlPropMask sMask = 0;
    static int sCopyBytes = sizeof(HtmlComputedValues);

    if (0 == pTree->pPrototypeCreator) {
        HtmlComputedValuesCreator *p;
        static CssProperty Black   = {CSS_CONST_BLACK, {"black"}};
        static CssProperty Medium  = {CSS_CONST_MEDIUM, {"medium"}};
        static CssProperty Trans   = {CSS_CONST_TRANSPARENT, {"transparent"}};
        HtmlComputedValues *pValues;
        char *values;
    
        int i;

        getPropertyDef(CSS_PROPERTY_VERTICAL_ALIGN);

        p = HtmlNew(HtmlComputedValuesCreator);
        p->pTree = pTree;
        pTree->pPrototypeCreator = p;
        pValues = &p->values;
        values = (char *)pValues;

	/* Initialise the CUSTOM properties. */
	pValues->eVerticalAlign = CSS_CONST_BASELINE;
        pValues->iLineHeight = PIXELVAL_NORMAL;
        pValues->iFlexShrink = 100;   /* 'flex-shrink' initial value 1.0 */
        pValues->eBackgroundSize = CSS_CONST_AUTO;
        /* iFlexGrow and iOrder default to 0 (struct is zeroed) */
        propertyValuesSetFontSize(p, &Medium);
        p->fontKey.zFontFamily = "Helvetica";

        /* Initialise the 'color' and 'background-color' properties */
        propertyValuesSetColor(p, &p->values.cColor, &Black);
        propertyValuesSetColor(p, &p->values.cBackgroundColor, &Trans);

        for (i = 0; i < sizeof(propdef) / sizeof(PropertyDef); i++) {
            PropertyDef *pDef = &propdef[i];

            if (pDef->isInherit) {
                sCopyBytes = MIN(sCopyBytes, pDef->iOffset);
            } else {
                sMask = (sMask & pDef->mask);
            }

            switch (pDef->eType) {
                case LENGTH:
                case BORDERWIDTH: {
                    int *pVal = (int *)(values + pDef->iOffset);

                    /* Todo: -zoom */
                    *pVal = pDef->iDefault;
                    break;
                }
    
                case ENUM: {
                    /* Default for enum values is the first value in
                     * the list returned by HtmlCssEnumeratedValues().
                     */
                    unsigned char *opt = HtmlCssEnumeratedValues(pDef->eProp);
                    *(unsigned char *)(values + pDef->iOffset) = *opt;
                    assert(*opt);
                    break;
                }
                case AUTOINTEGER: {
                    /* Default is 'auto' */
                    *(int *)(values + pDef->iOffset) = PIXELVAL_AUTO;
                    break;
                }
                default: /* do nothing */
                    break;
            }
        }

        assert(p->em_mask == 0);
        assert(p->ex_mask == 0);
        assert(p->rem_mask == 0);
        for (i = 0; i < sizeof(propdef) / sizeof(PropertyDef); i++) {
            assert(
                (!propdef[i].isInherit && propdef[i].iOffset < sCopyBytes) ||
                (propdef[i].isInherit && propdef[i].iOffset >= sCopyBytes) ||
                propdef[i].eType == CUSTOM
            );
        }
    }


    *piCopyBytes = sCopyBytes;
    *pMask = sMask;
    return pTree->pPrototypeCreator;
}

/*
 *---------------------------------------------------------------------------
 *
 * HtmlComputedValuesInit --
 *   
 *     Initialise an HtmlComputedValuesCreator structure.
 *
 * Results:
 *     None.
 *
 * Side effects:
 *     Initialises *p.
 *
 *---------------------------------------------------------------------------
 */
void
HtmlComputedValuesInit(pTree, pNode, pParent, p)
    HtmlTree *pTree;
    HtmlNode *pNode;                 /* Node to use for LOG blocks */
    HtmlNode *pParent;               /* Node to inherit properties from */
    HtmlComputedValuesCreator *p;
{
    HtmlComputedValues *pValues = &p->values;
    char *values = (char *)pValues;

    HtmlPropMask iCopyMask = 0;
    int iCopyBytes = 0;
    HtmlComputedValuesCreator *pPrototype;

    if (0 == pParent) {
        pParent = HtmlNodeParent(pNode);
    }

    /* Copy non-inherited values from the prototype creator object. If
     * there is no parent node, then this is all there is to do.
     */
    pPrototype = getPrototypeCreator(pTree, &iCopyMask, &iCopyBytes);
    memcpy(p, pPrototype, sizeof(HtmlComputedValuesCreator));
    p->pTree = pTree;
    p->pParent = pParent;
    p->pNode = pNode;

    /* Copy property values that are inherited by default from the 
     * properties of the parent node, if there is one.
     */
    if (pParent) {
        int nBytes = sizeof(HtmlComputedValues) - iCopyBytes;
        char *pvalues = (char *)((HtmlElementNode *)pParent)->pPropertyValues;
        HtmlComputedValues *pParentValues = (HtmlComputedValues *)pValues;
        memcpy(&values[iCopyBytes], &pvalues[iCopyBytes], nBytes);
        memcpy(&p->fontKey, pValues->fFont->pKey, sizeof(HtmlFontKey));
        pValues->mask =
            (pValues->mask & iCopyMask) | (pParentValues->mask & !iCopyMask);
    }

    p->values.cColor->nRef++;
    p->values.cBackgroundColor->nRef++;
    HtmlImageRef(p->values.imListStyleImage);

    assert(!p->values.cBorderTopColor);
    assert(!p->values.cBorderRightColor);
    assert(!p->values.cBorderBottomColor);
    assert(!p->values.cBorderLeftColor);
    assert(!p->values.cOutlineColor);
    assert(!p->values.cBoxShadowColor);
    assert(!p->values.pGridColumns);
    assert(!p->values.pGridRows);
}

/*
 *---------------------------------------------------------------------------
 *
 * propertyValuesTclScript --
 *   
 * Results:
 *
 * Side effects:
 *
 *---------------------------------------------------------------------------
 */
static int 
propertyValuesTclScript(p, eProp, zScript)
    HtmlComputedValuesCreator *p;
    int eProp;
    const char *zScript;
{
    int rc;
    const char *zRes;
    CssProperty *pVal;
    Tcl_Interp *interp = p->pTree->interp;
    Tcl_Obj *pCommand = HtmlNodeCommand(p->pTree, p->pNode);

    Tcl_SetVar2Ex(interp, "N", 0, pCommand, 0);
    rc = Tcl_Eval(interp, zScript);
    zRes = Tcl_GetStringResult(interp);
    if (rc == TCL_ERROR) {
        if (*zRes) {
    	    /* A tcl() script has returned a value that caused a type-mismatch
             * error. Run the -logcmd script if one exists.
             */
            LOG {
                HtmlLog(p->pTree, "STYLEENGINE", "%s "
                    "tcl() script error: %s",
                    Tcl_GetString(HtmlNodeCommand(p->pTree, p->pNode)), zRes
                );
            }
        }
        return 1;
    }

    assert(zRes);
    pVal = HtmlCssStringToProperty(zRes, -1);

    if (HtmlComputedValuesSet(p, eProp, pVal)) {
	/* A tcl() script has returned a value that caused a type-mismatch
         * error. Run the -logcmd script if one exists.
         */
        LOG {
            HtmlLog(p->pTree, "STYLEENGINE", "%s "
                "tcl() script result is type mismatch for property '%s'",
                Tcl_GetString(HtmlNodeCommand(p->pTree, p->pNode)),
                HtmlCssPropertyToString(eProp)
            );
        }
        HtmlFree(pVal);
        return 1;
    }

    /* Now that we've successfully called HtmlComputedValuesSet(), the
     * CssProperty structure (it's associated string data is what matters)
     * cannot be HtmlFree(0, )d until after HtmlComputedValuesFinish() is 
     * called.
     *
     * So we make a linked list of such structures at p->pDeleteList using
     * CssProperty.v.p as the pNext pointer.
     * 
     * HtmlComputedValuesFinish() deletes the list when it is called.
     */
    HtmlComputedValuesFreeProperty(p, pVal);

    return 0;
}

/*
 *---------------------------------------------------------------------------
 *
 * propertyValuesAttr --
 *
 *     Used to handle the special CSS syntax attr(). Tkhtml supports
 *     the following extensions to this syntax:
 *
 *         attr(<attr-name>)
 *         attr(<attr-name> <modifiers>)
 *         attr(<attr-name> <modifiers> <ancestor-tag>)
 *         attr(<attr-name> <modifiers> <ancestor-tag> <value>)
 *
 *     Where modifiers is currently either "n" or "l":
 *
 *         n  ->  normal
 *         l  ->  length
 *   
 * Results:
 *
 * Side effects:
 *
 *---------------------------------------------------------------------------
 */
static int 
propertyValuesAttr(p, eProp, zArglist)
    HtmlComputedValuesCreator *p;
    int eProp;
    const char *zArglist;
{
    int rc = 1;
    char *zCopy;
    const char *zCsr;
    const char *zEnd;
    int n;

    char *zAttr = 0;
    char *zMod = 0;
    char *zAncestor = 0;
    char *zValue = 0;
    HtmlNode *pNode = p->pNode;

    zCopy = (char *)HtmlAlloc("tmp", strlen(zArglist) + 1);
    strcpy(zCopy, zArglist);
    zCsr = zCopy;
    zEnd = &zCopy[strlen(zCopy)];

    zAttr = (char *)HtmlCssGetNextListItem(zCsr, zEnd-zCsr, &n);
    if (zAttr) {
        zAttr[n] = '\0';
        zCsr = &zAttr[n+1];
        zMod = (char *)HtmlCssGetNextListItem(zCsr, zEnd-zCsr, &n);
    }
    if (zMod) {
        zMod[n] = '\0';
        zCsr = &zMod[n+1];
        zAncestor = (char *)HtmlCssGetNextListItem(zCsr, zEnd-zCsr, &n);
    }
    if (zAncestor) {
        zAncestor[n] = '\0';
        zCsr = &zAncestor[n+1];
        zValue = (char *)HtmlCssGetNextListItem(zCsr, zEnd-zCsr, &n);
    }

    if (zAncestor) {
        while (pNode && stricmp(zAncestor, HtmlNodeTagName(pNode))){
            pNode = HtmlNodeParent(pNode);
        }
    }
    
    if (pNode) {
        const char *zVal = HtmlNodeAttr(pNode, zAttr);
        if (zVal) {
            CssProperty *pProp = HtmlCssStringToProperty(zValue?zValue:zVal,-1);
            if (zMod && *zMod=='l' && pProp->eType == CSS_TYPE_FLOAT) {
                pProp->eType = CSS_TYPE_PX;
            }
            rc = HtmlComputedValuesSet(p, eProp, pProp);
            HtmlComputedValuesFreeProperty(p, pProp);
        }
    }
    HtmlFree(zCopy);
    return rc;
}

void HtmlComputedValuesFreeProperty(p, pProp)
    HtmlComputedValuesCreator *p;
    CssProperty *pProp;
{
    pProp->v.p = (void *)p->pDeleteList;
    p->pDeleteList = pProp;
}

/*
 *---------------------------------------------------------------------------
 *
 * HtmlComputedValuesSet --
 *
 *     One or more calls to HtmlComputedValuesSet() take place between the
 *     HtmlComputedValuesInit() and HtmlComputedValuesFinish() calls (see
 *     comments above HtmlComputedValuesInit() for an API summary). The value
 *     of property eProp (one of the CSS_PROPERTY_XXX values) in either the
 *     HtmlComputedValues or HtmlFontKey structure is set to the value
 *     contained by pProp.
 *
 *     Note: If pProp contains a pointer to a string, then the string must
 *           remain valid until HtmlComputedValuesFinish() is called (see the
 *           'font-family property handling below). 
 *
 * Results: 
 *     Zero to indicate the value was set successfully, or non-zero to
 *     indicate a type-mismatch.
 *
 * Side effects:
 *     None.
 *
 *---------------------------------------------------------------------------
 */
int 
HtmlComputedValuesSet(p, eProp, pProp)
    HtmlComputedValuesCreator *p;
    int eProp;
    CssProperty *pProp;
{
    PropertyDef *pDef = getPropertyDef(eProp);

    if (!pProp) {
        return 0;
    }

    LOG {
        Tcl_Obj *pCmd = HtmlNodeCommand(p->pTree, p->pNode);
        if (pCmd) {
            char *zFree;
            char *zPropVal = HtmlPropertyToString(pProp, &zFree);
            HtmlLog(p->pTree, "STYLEENGINE", "%s %s -> %s",
                    Tcl_GetString(pCmd),
                    HtmlCssPropertyToString(eProp), zPropVal
            );
            if (zFree) HtmlFree(zFree);
        }
    }

    /* Silently ignore any attempt to set a root-node property to 'inherit'.
     * It's not a type-mismatch, we just want to leave the value unchanged.
     */
    if (pProp->eType == CSS_CONST_INHERIT && !p->pParent) {
        return 0;
    }

    /* Special case - a Tcl script to evaluate */
    if (pProp->eType == CSS_TYPE_TCL) {
        return propertyValuesTclScript(p, eProp, pProp->v.zVal);
    }

    /* Special case number 2 - attr() */
    if (pProp->eType == CSS_TYPE_ATTR) {
        return propertyValuesAttr(p, eProp, pProp->v.zVal);
    }

    if (pDef) {
        switch (pDef->eType) {
            case ENUM: {
                unsigned char *options = HtmlCssEnumeratedValues(eProp);
                unsigned char *pEVar;
                pEVar = (unsigned char *)&p->values + pDef->iOffset;
                return propertyValuesSetEnum(p, pEVar, options, pProp);
            }
            case LENGTH: {
                int *pIVar = (int*)((unsigned char*)&p->values + pDef->iOffset);
                int setsizemask = pDef->setsizemask;
                return propertyValuesSetSize(
                    p, pIVar, pDef->mask, pProp, setsizemask
                );
            }
            case BORDERWIDTH: {
                int *pBVar = (int*)((unsigned char*)&p->values + pDef->iOffset);
                return propertyValuesSetBorderWidth(
                    p, pBVar, pDef->mask, pProp
                );
            }
            case AUTOINTEGER: {
                int *pAVar = (int*)((unsigned char*)&p->values + pDef->iOffset);
                return propertyValuesSetAutoInteger(p, pProp, pAVar);
            }
            case CUSTOM: {
                return pDef->xSet(p, pProp);
            }
            case COLOR: {
                HtmlColor **pCVar; 
                pCVar = (HtmlColor **)((char *)&p->values + pDef->iOffset);
                return propertyValuesSetColor(p, pCVar, pProp);
            }
            case COUNTERLIST: {
                HtmlCounterList **ppCL; 
                ppCL= (HtmlCounterList **)((char *)&p->values + pDef->iOffset);
                return propertyValuesSetCounterList(p, ppCL, eProp, pProp);
            }
            case IMAGE: {
                HtmlImage2 **pI2Var; 
                pI2Var = (HtmlImage2 **)
                    ((unsigned char *)&p->values + pDef->iOffset);
                return propertyValuesSetImage(p, pI2Var, pProp);
            }
        }
    }
    return 1;
}

/*
 *---------------------------------------------------------------------------
 *
 * allocateNewFont --
 *
 *     Allocate a new HtmlFont structure and populate it with the font
 *     described by *pFontKey. The HtmlFont.nRef counter is set to 0 when this
 *     function returns.
 *
 * Results: 
 *
 * Side effects:
 *     None.
 *
 *---------------------------------------------------------------------------
 */
static void * 
allocateNewFont(clientData)
    ClientData clientData;
{
    HtmlComputedValuesCreator *p = (HtmlComputedValuesCreator *)clientData;
    HtmlTree *pTree = p->pTree;
    HtmlFontKey *pFontKey = &p->fontKey;
    Tk_Window tkwin = pTree->tkwin;

    Tcl_Interp *interp = pTree->interp;
    int isForceFontMetrics = pTree->options.forcefontmetrics;
    Tk_Font tkfont = 0;
    const char *DEFAULT_FONT_FAMILY = "Helvetica";

    const char *zFamily = pFontKey->zFontFamily;
    int isItalic = pFontKey->isItalic;
    int isBold = pFontKey->isBold;

    char zTkFontName[256];      /* Tk font name */
    HtmlFont *pFont;


    /* Local variable iFontSize is in points - not thousandths */
    int iFontSize;
    float fontsize = ((float)pFontKey->iFontSize / (float)HTML_IFONTSIZE_SCALE);
    fontsize = fontsize * pTree->options.fontscale * pTree->options.zoom;

#if 0
    if (isForceFontMetrics) {
        iFontSize = INTEGER(fontsize * 0.9);
    } else {
        iFontSize = INTEGER(fontsize);
    }
#else
    iFontSize = INTEGER(fontsize);
#endif

    do {
        sprintf(zTkFontName, "{%s} %d%.8s%.8s", 
             zFamily,
             iFontSize,
             isItalic ? " italic" : "", 
             isBold ? " bold" : ""
        );

        tkfont = Tk_GetFont(interp, tkwin, zTkFontName);
        if (!tkfont) {
            if (isItalic) {
                isItalic = 0;
            } else if (isBold) {
                isBold = 0;
            } else if (zFamily != DEFAULT_FONT_FAMILY) {
                zFamily = DEFAULT_FONT_FAMILY;
            } else if (iFontSize != 10) {
                iFontSize = 10;
            } else {
                assert(0);
                return 0;
            }
        }

    } while (0 == tkfont);

    pFont = (HtmlFont *)HtmlClearAlloc(
        "HtmlFont", sizeof(HtmlFont) + strlen(zTkFontName)+1
    );
    pFont->nRef = 0;
    pFont->tkfont = tkfont;
    pFont->zFont = (char *)&pFont[1];
    strcpy(pFont->zFont, zTkFontName);

    Tk_GetFontMetrics(tkfont, &pFont->metrics);
    pFont->space_pixels = Tk_TextWidth(tkfont, " ", 1);

    /* Set the number of pixels to be used for 1 "em" unit for this font.
     * Setting the em-pixels to the ascent + the descent worked Ok for
     * the old X11 fonts. However the value seems kind of large with the
     * new Xft fonts (Tk 8.5). 
     */
    pFont->em_pixels = pFont->metrics.ascent + pFont->metrics.descent;
    if (isForceFontMetrics) {
        float ratio;
        Tk_FontMetrics *pMet = &pFont->metrics;

        char zBuf[24];
        if (iFontSize >= 0) {
            sprintf(zBuf, "%.3fp", fontsize);
            Tk_GetPixels(interp, tkwin, zBuf, &pFont->em_pixels);
        } else {
            pFont->em_pixels = -1 * iFontSize;
        }

        pMet->linespace = pMet->ascent + pMet->descent;
        if (pFont->em_pixels < pMet->linespace) {
            ratio = (float)pFont->em_pixels / (float)pMet->linespace;
            pMet->ascent = INTEGER((float)pMet->ascent * ratio);
            pMet->descent = pFont->em_pixels - pMet->ascent;
            pMet->linespace = pFont->em_pixels;
        }
    } 

    /* Determine the x-height of the font. See ticket #221. 
     *
     * The case dealing specifically with the "Ahem" font is added so
     * that the official CSS 2.1 test suite can be more easily used to 
     * test Hv3. Ticket #221 describes this issue further.
     */
    pFont->ex_pixels = Tk_TextWidth(tkfont, "x", 1);
    if (0 == stricmp("Ahem", zFamily)) {
        pFont->ex_pixels = ((pFont->em_pixels * 4) / 5);
    }

    return (void *)pFont;
}
    
/*
 *---------------------------------------------------------------------------
 *
 * setDisplay97 --
 *
 *     Modify the value of the 'display' property in the structure pointed 
 *     to by argument p according to the table in section 9.7 of the CSS 
 *     2.1 spec.
 *
 * Results: 
 *
 * Side effects:
 *     None.
 *
 *---------------------------------------------------------------------------
 */
static void
setDisplay97(p)
    HtmlComputedValuesCreator *p;
{
    switch (p->values.eDisplay) {
        case CSS_CONST_INLINE_TABLE:
            p->values.eDisplay = CSS_CONST_TABLE;
            break;
        case CSS_CONST_INLINE_FLEX:
            /* Blockification per css-display-3: inline-flex -> flex */
            p->values.eDisplay = CSS_CONST_FLEX;
            break;
        case CSS_CONST_INLINE_GRID:
            /* Blockification per css-display-3: inline-grid -> grid */
            p->values.eDisplay = CSS_CONST_GRID;
            break;
        case CSS_CONST_INLINE:
        case CSS_CONST_INLINE_BLOCK:
        case CSS_CONST_RUN_IN:
        case CSS_CONST_TABLE_ROW_GROUP:
        case CSS_CONST_TABLE_COLUMN:
        case CSS_CONST_TABLE_COLUMN_GROUP:
        case CSS_CONST_TABLE_HEADER_GROUP:
        case CSS_CONST_TABLE_FOOTER_GROUP:
        case CSS_CONST_TABLE_ROW:
        case CSS_CONST_TABLE_CELL:
        case CSS_CONST_TABLE_CAPTION:
            p->values.eDisplay = CSS_CONST_BLOCK;
            break;
    }
}

/*
 *---------------------------------------------------------------------------
 *
 * HtmlComputedValuesFinish --
 *
 * Results: 
 *
 * Side effects:
 *     None.
 *
 *---------------------------------------------------------------------------
 */
HtmlComputedValues *
HtmlComputedValuesFinish(p)
    HtmlComputedValuesCreator *p;
{
    Tcl_HashEntry *pEntry;
    int ne;                /* New Entry */
    HtmlFont *pFont;
    int ii;
    HtmlComputedValues *pValues = 0;
    HtmlColor *pColor;

#define OFFSET(x) offsetof(HtmlComputedValues, x)
    struct EmExMap {
        HtmlPropMask mask;
        int offset;
    } emexmap[] = {
        {PROP_MASK_WIDTH,               OFFSET(iWidth)},
        {PROP_MASK_MIN_WIDTH,           OFFSET(iMinWidth)},
        {PROP_MASK_MAX_WIDTH,           OFFSET(iMaxWidth)},
        {PROP_MASK_HEIGHT,              OFFSET(iHeight)},
        {PROP_MASK_MIN_HEIGHT,          OFFSET(iMinHeight)},
        {PROP_MASK_MAX_HEIGHT,          OFFSET(iMaxHeight)},
        {PROP_MASK_MARGIN_TOP,          OFFSET(margin.iTop)},
        {PROP_MASK_MARGIN_RIGHT,        OFFSET(margin.iRight)},
        {PROP_MASK_MARGIN_BOTTOM,       OFFSET(margin.iBottom)},
        {PROP_MASK_MARGIN_LEFT,         OFFSET(margin.iLeft)},
        {PROP_MASK_PADDING_TOP,         OFFSET(padding.iTop)},
        {PROP_MASK_PADDING_RIGHT,       OFFSET(padding.iRight)},
        {PROP_MASK_PADDING_BOTTOM,      OFFSET(padding.iBottom)},
        {PROP_MASK_PADDING_LEFT,        OFFSET(padding.iLeft)},
        {PROP_MASK_VERTICAL_ALIGN,      OFFSET(iVerticalAlign)},
        {PROP_MASK_BORDER_TOP_WIDTH,    OFFSET(border.iTop)},
        {PROP_MASK_BORDER_RIGHT_WIDTH,  OFFSET(border.iRight)},
        {PROP_MASK_BORDER_BOTTOM_WIDTH, OFFSET(border.iBottom)},
        {PROP_MASK_BORDER_LEFT_WIDTH,   OFFSET(border.iLeft)},
        {PROP_MASK_LINE_HEIGHT,         OFFSET(iLineHeight)},
        {PROP_MASK_OUTLINE_WIDTH,       OFFSET(iOutlineWidth)},
        {PROP_MASK_TOP,                 OFFSET(position.iTop)},
        {PROP_MASK_BOTTOM,              OFFSET(position.iBottom)},
        {PROP_MASK_LEFT,                OFFSET(position.iLeft)},
        {PROP_MASK_RIGHT,               OFFSET(position.iRight)},
        {PROP_MASK_TEXT_INDENT,         OFFSET(iTextIndent)},
        {PROP_MASK_FLEX_BASIS,          OFFSET(iFlexBasis)},
        {PROP_MASK_ROW_GAP,             OFFSET(iRowGap)},
        {PROP_MASK_COLUMN_GAP,          OFFSET(iColumnGap)}
    };
#undef OFFSET

    Tcl_HashTable *pFontHash = &p->pTree->fontcache.aHash;

    /* Find the font to use. If there is not a matching font in the font hash
     * table already, allocate a new one.
     */
    pEntry = Tcl_CreateHashEntry(pFontHash, (char *)&p->fontKey, &ne);
    if (ne) {
#ifndef TKHTML_ENABLE_PROFILE
        pFont = (HtmlFont *)allocateNewFont((ClientData)p);
#else
        pFont = (HtmlFont *)HtmlInstrumentCall2(p->pTree->pInstrumentData, 
             HTML_INSTRUMENT_ALLOCATE_FONT, allocateNewFont, (ClientData)p
        );
#endif
        assert(pFont);
        Tcl_SetHashValue(pEntry, pFont);
        pFont->pKey = (HtmlFontKey *)Tcl_GetHashKey(pFontHash, pEntry);
    } else {
        pFont = Tcl_GetHashValue(pEntry);
        if (pFont->nRef == 0) {
            HtmlFontCache *pCache = &p->pTree->fontcache;
            if (pFont == pCache->pLruHead) {
                pCache->pLruHead = pCache->pLruHead->pNext;
                if (!pCache->pLruHead) {
                    pCache->pLruTail = 0;
                }
            } else {
                HtmlFont *pCsr = pCache->pLruHead;
                while (pCsr->pNext) {
                    if (pCsr->pNext == pFont) {
                        pCsr->pNext = pFont->pNext;
                        if (!pCsr->pNext) {
                            assert(pCache->pLruTail == pFont);
                            pCache->pLruTail = pCsr;
                        }
                        break;
                    }
                    pCsr = pCsr->pNext;
                }
            }
            pFont->pNext = 0;
            pCache->nZeroRef--;
        }
    }
    pFont->nRef++;
    p->values.fFont = pFont;
    pEntry = 0;
    ne = 0;

    /* Now that we have the font, update all the property values that are
     * currently stored in 'em' or 'ex' form so that they are in pixels.
     */
    for (ii = 0; ii < sizeof(emexmap)/sizeof(struct EmExMap); ii++) {
        struct EmExMap *pMap = &emexmap[ii];
        int h;             /* Computed value in hundrenths of pixels */
        int *pVal = 0;
        if (p->em_mask & pMap->mask) {
            pVal = (int *)(((unsigned char *)&p->values) + pMap->offset);
            h = (*pVal * pFont->em_pixels);
        } else if (p->ex_mask & pMap->mask) {
            pVal = (int *)(((unsigned char *)&p->values) + pMap->offset);
            h = (*pVal * pFont->ex_pixels);
        } else if (p->rem_mask & pMap->mask) {
            /* 'rem' - the em size of the root element font. When the
             * root element itself is being styled, its computed values
             * do not exist yet; use this node's own font (em == rem on
             * the root). The root is always styled first, so all other
             * nodes see the real root font here.
             */
            HtmlFont *pRemFont = pFont;
            HtmlNode *pRoot = p->pTree->pRoot;
            if (pRoot && pRoot != p->pNode) {
                HtmlComputedValues *pRootV = HtmlNodeComputedValues(pRoot);
                if (pRootV) pRemFont = pRootV->fFont;
            }
            pVal = (int *)(((unsigned char *)&p->values) + pMap->offset);
            h = (*pVal * pRemFont->em_pixels);
        }

        if (pVal) {
            h += ((h>0)?50:-50);
            *pVal = h / 100;
        }
    }

    /* Resolve the CSS3 'currentColor' keyword: any color field that was
     * set to the sColorCurrent sentinel now takes the computed value of
     * 'color'. ('currentColor' on the 'color' property itself was
     * already handled, as inherit, in propertyValuesSetColor().)
     */
    {
        HtmlColor **apCC[] = {
            &p->values.cBackgroundColor,
            &p->values.cBorderTopColor,
            &p->values.cBorderRightColor,
            &p->values.cBorderBottomColor,
            &p->values.cBorderLeftColor,
            &p->values.cOutlineColor,
            &p->values.cBoxShadowColor,
        };
        int iCC;
        for (iCC = 0; iCC < (int)(sizeof(apCC)/sizeof(apCC[0])); iCC++) {
            if (*apCC[iCC] == &sColorCurrent) {
                sColorCurrent.nRef--;
                *apCC[iCC] = p->values.cColor;
                p->values.cColor->nRef++;
            }
        }
    }

    /* If no value has been assigned to any of the 'border-xxx-color'
     * properties, then copy the value of the 'color' property.
     */
    pColor = p->values.cColor;
    if (!p->values.cBorderTopColor) {
        p->values.cBorderTopColor = pColor;
        pColor->nRef++;
    }
    if (!p->values.cBorderRightColor) {
        p->values.cBorderRightColor = pColor;
        pColor->nRef++;
    }
    if (!p->values.cBorderBottomColor) {
        p->values.cBorderBottomColor = pColor;
        pColor->nRef++;
    }
    if (!p->values.cBorderLeftColor) {
        p->values.cBorderLeftColor = pColor;
        pColor->nRef++;
    }
    if (!p->values.cOutlineColor) {
        p->values.cOutlineColor = pColor;
        pColor->nRef++;
    }

    /* Post-processing for the 'vertical-align' property:
     * 
     *     1. If the value was specified as a percentage, transform it
     *        to a pixel length here. This is tricky, because the computed 
     *        value of 'line-height' (the property percentages are calculated
     *        relative to) may be stored as a multiple of the font em-pixels.
     *
     *        The reason iLineHeight is not always stored as an absolute
     *        pixel value is that if it is specified as a <number>, it
     *        is equivalent to an em-pixels value for the current node, but 
     *        the inherited value is as specified.
     *
     *     2. If the node is a table-cell, then the only valid values are 
     *        "baseline", "top", "middle" and "bottom". If anything else has
     *        been specified, set the property to "baseline" instead.
     */
    if (p->eVerticalAlignPercent) {
        int line_height = p->values.iLineHeight;
        if (line_height == PIXELVAL_NORMAL) {
            line_height = -100;
        }
        if (line_height < 0) {
            line_height = (line_height * pFont->em_pixels) / -100;
        }
        p->values.iVerticalAlign = (p->values.iVerticalAlign*line_height)/10000;
    }
    if (p->values.eDisplay == CSS_CONST_TABLE_CELL && 
        p->values.eVerticalAlign != CSS_CONST_TOP &&
        p->values.eVerticalAlign != CSS_CONST_BOTTOM &&
        p->values.eVerticalAlign != CSS_CONST_MIDDLE
    ) {
        p->values.eVerticalAlign = CSS_CONST_BASELINE;
    }

    /* The following block implements section 9.7 of the CSS 2.1 
     * specification. Refer there for details.
     */
    if (
        p->values.ePosition == CSS_CONST_ABSOLUTE || 
        p->values.ePosition == CSS_CONST_FIXED
    ) {
        p->values.eFloat = CSS_CONST_NONE;
        setDisplay97(p);
    }
    else if (p->values.eFloat != CSS_CONST_NONE) {
        setDisplay97(p);
    }
    else if (p->pNode == p->pTree->pRoot) {
        setDisplay97(p);
    }

    /* This is section 9.4.3 of the same document. Massaging 'left',
     * 'right', 'top' and 'bottom' if the 'position' property is set to
     * "relative".
     */
    if (p->values.ePosition == CSS_CONST_RELATIVE) {
        /* First for 'left' and 'right' */
        if (p->values.position.iLeft == PIXELVAL_AUTO) {
            if (p->values.position.iRight == PIXELVAL_AUTO) {
                p->values.position.iRight = 0;
                p->values.position.iLeft = 0;
            } else {
                p->values.position.iLeft =
                    (p->values.calcmask & PROP_MASK_RIGHT)
                    ? HTML_CALCPCT_NEG(p->values.position.iRight)
                    : -1 * p->values.position.iRight;
                p->values.mask =
                    (p->values.mask & ~(PROP_MASK_LEFT)) |
                    ((p->values.mask & PROP_MASK_RIGHT) ? PROP_MASK_LEFT : 0);
                p->values.calcmask =
                    (p->values.calcmask & ~(PROP_MASK_LEFT)) |
                    ((p->values.calcmask & PROP_MASK_RIGHT)
                        ? PROP_MASK_LEFT : 0);
            }
        } else {
            p->values.position.iRight =
                (p->values.calcmask & PROP_MASK_LEFT)
                ? HTML_CALCPCT_NEG(p->values.position.iLeft)
                : -1 * p->values.position.iLeft;
            p->values.mask =
                (p->values.mask & ~(PROP_MASK_RIGHT)) |
                ((p->values.mask & PROP_MASK_LEFT) ? PROP_MASK_RIGHT : 0);
            p->values.calcmask =
                (p->values.calcmask & ~(PROP_MASK_RIGHT)) |
                ((p->values.calcmask & PROP_MASK_LEFT)
                    ? PROP_MASK_RIGHT : 0);
        }

        /* Then for 'top' and 'bottom' */
        if (p->values.position.iTop == PIXELVAL_AUTO) {
            if (p->values.position.iBottom == PIXELVAL_AUTO) {
                p->values.position.iBottom = 0;
                p->values.position.iTop = 0;
            } else {
                p->values.position.iTop =
                    (p->values.calcmask & PROP_MASK_BOTTOM)
                    ? HTML_CALCPCT_NEG(p->values.position.iBottom)
                    : -1 * p->values.position.iBottom;
                p->values.mask =
                    (p->values.mask & ~(PROP_MASK_TOP)) |
                    ((p->values.mask & PROP_MASK_BOTTOM) ? PROP_MASK_TOP : 0);
                p->values.calcmask =
                    (p->values.calcmask & ~(PROP_MASK_TOP)) |
                    ((p->values.calcmask & PROP_MASK_BOTTOM)
                        ? PROP_MASK_TOP : 0);
            }
        } else {
            p->values.position.iBottom =
                (p->values.calcmask & PROP_MASK_TOP)
                ? HTML_CALCPCT_NEG(p->values.position.iTop)
                : -1 * p->values.position.iTop;
            p->values.mask =
                (p->values.mask & ~(PROP_MASK_BOTTOM)) |
                ((p->values.mask & PROP_MASK_TOP) ? PROP_MASK_BOTTOM : 0);
            p->values.calcmask =
                (p->values.calcmask & ~(PROP_MASK_BOTTOM)) |
                ((p->values.calcmask & PROP_MASK_TOP)
                    ? PROP_MASK_BOTTOM : 0);
        }
    }

    /* CSS Overflow 3, section 3.1: if one of 'overflow-x'/'overflow-y'
     * is "visible" and the other is not, the "visible" one computes to
     * "auto". A box is therefore either visible on both axes or a
     * clip/scroll container on both, which is what lets a single
     * CanvasOverflow clip rectangle (htmldraw.c) serve both axes.
     */
    if (p->values.eOverflowX != p->values.eOverflowY) {
        if (p->values.eOverflowX == CSS_CONST_VISIBLE) {
            p->values.eOverflowX = CSS_CONST_AUTO;
        } else if (p->values.eOverflowY == CSS_CONST_VISIBLE) {
            p->values.eOverflowY = CSS_CONST_AUTO;
        }
    }

    if (
        p->values.eDisplay == CSS_CONST_TABLE_CAPTION
        || p->values.eDisplay == CSS_CONST_RUN_IN
        /* || p->values.eDisplay == CSS_CONST_INLINE_BLOCK */
    ) {
        p->values.eDisplay = CSS_CONST_BLOCK;
    }
    if (p->values.eDisplay == CSS_CONST_INLINE_TABLE) {
        p->values.eDisplay = CSS_CONST_TABLE;
    }

    /* Look the values structure up in the hash-table. */
    pEntry = Tcl_CreateHashEntry(&p->pTree->aValues, (char *)&p->values, &ne);
    pValues = (HtmlComputedValues *)Tcl_GetHashKey(&p->pTree->aValues, pEntry);
    assert(!ne || !pValues->imZoomedBackgroundImage);
    if (!ne) {
	/* If this is not a new entry, we need to decrement the reference count
         * on the font, image and color values.
         */
        pValues->fFont->nRef--;
        pValues->cColor->nRef--;
        pValues->cBackgroundColor->nRef--;
        pValues->cBorderTopColor->nRef--;
        pValues->cBorderRightColor->nRef--;
        pValues->cBorderBottomColor->nRef--;
        pValues->cBorderLeftColor->nRef--;
        pValues->cOutlineColor->nRef--;
        if (pValues->cBoxShadowColor) pValues->cBoxShadowColor->nRef--;
        if (pValues->pGridColumns) pValues->pGridColumns->nRef--;
        if (pValues->pGridRows) pValues->pGridRows->nRef--;
        assert(!pValues->pGridColumns || pValues->pGridColumns->nRef > 0);
        assert(!pValues->pGridRows || pValues->pGridRows->nRef > 0);
        assert(pValues->fFont->nRef > 0);
        assert(pValues->cColor->nRef > 0);
        assert(pValues->cBackgroundColor->nRef > 0);
        assert(pValues->cBorderTopColor->nRef > 0);
        assert(pValues->cBorderRightColor->nRef > 0);
        assert(pValues->cBorderBottomColor->nRef > 0);
        assert(pValues->cBorderLeftColor->nRef > 0);
        assert(pValues->cOutlineColor->nRef > 0);
        assert(!pValues->cBoxShadowColor||pValues->cBoxShadowColor->nRef > 0);
        HtmlImageFree(pValues->imReplacementImage);
        HtmlImageFree(pValues->imBackgroundImage);
        HtmlImageFree(pValues->imListStyleImage);
    }
    HtmlImageCheck(pValues->imReplacementImage);
    HtmlImageCheck(pValues->imBackgroundImage);
    HtmlImageCheck(pValues->imListStyleImage);

    if (pValues->imBackgroundImage && !pValues->imZoomedBackgroundImage) {
        int w = PIXELVAL_AUTO;
        int h = PIXELVAL_AUTO;
        HtmlImage2 *pZ = HtmlImageScale(pValues->imBackgroundImage, &w, &h, 1);
        pValues->imZoomedBackgroundImage = pZ;
    }

    if (p->pContent) {
        HtmlStyleHandleCounters(p->pTree, pValues);
        propertyValuesCalculateContent(p);
    }

    /* Delete any CssProperty structures allocated for Tcl properties */
    if (p->pDeleteList) {
        CssProperty *p1 = p->pDeleteList;
        while (p1) {
            CssProperty *p2 = (CssProperty *)p1->v.p;
            HtmlFree(p1);
            p1 = p2;
        }
        p->pDeleteList = 0;
    }

    pValues->nRef++;
    return pValues;
}

/*
 *---------------------------------------------------------------------------
 *
 * HtmlFontRelease --
 *
 *     Decrement the refcount of font pFont. Fonts are deleted when
 *     the refcount reaches 0.
 *
 * Results: 
 *
 *     None.
 *
 * Side effects:
 *     May delete pFont.
 *
 *---------------------------------------------------------------------------
 */
void 
HtmlFontRelease(pTree, pFont)
    HtmlTree *pTree;
    HtmlFont *pFont;
{
    if (pFont) {
        pFont->nRef--;
        assert(pFont->nRef >= 0);
        if (pFont->nRef == 0) {
            HtmlFontCache *p = &pTree->fontcache;
            assert(pFont->pNext == 0);
            assert((p->pLruTail&&p->pLruHead) || (!p->pLruTail&&!p->pLruHead));
            if (p->pLruTail) {
                p->pLruTail->pNext = pFont;
            }else{
                p->pLruHead = pFont;
            }
            p->pLruTail = pFont;

            p->nZeroRef++;
            if (p->nZeroRef > HTML_MAX_ZEROREF_FONTS) {
                Tcl_HashEntry *pEntry;
                HtmlFont *pRem = p->pLruHead;
                const char *pKey = (const char *)pRem->pKey;

                p->pLruHead = pRem->pNext;
                if (!p->pLruHead) {
                    p->pLruTail = 0;
                }
                pEntry = Tcl_FindHashEntry(&p->aHash, pKey);
                Tcl_DeleteHashEntry(pEntry);
                Tk_FreeFont(pRem->tkfont);
                HtmlFree(pRem);
            }
        }
    }
}

/*
 *---------------------------------------------------------------------------
 *
 * HtmlFontReference --
 *
 *     Increment the refcount of font pFont.
 *
 * Results: 
 *
 *     None.
 *
 * Side effects:
 *     None.
 *
 *---------------------------------------------------------------------------
 */
void 
HtmlFontReference(pFont)
    HtmlFont *pFont;
{
    assert(pFont);
    assert(pFont->nRef >= 0);
    pFont->nRef++;
}

void 
HtmlComputedValuesReference(pValues)
    HtmlComputedValues *pValues;
{
    assert(pValues->nRef > 0);
    pValues->nRef++;
}

void 
HtmlComputedValuesRelease(pTree, pValues)
    HtmlTree *pTree;
    HtmlComputedValues *pValues;
{
    if (pValues) {
        pValues->nRef--;
        assert(pValues->nRef >= 0);

        /* If the reference count on this values structure has reached 0, then
         * decrement the reference counts on the font and colors and delete the
         * values structure hash entry.
         */
        if (pValues->nRef == 0) {
            Tcl_HashEntry *pEntry;
    
            pEntry = Tcl_FindHashEntry(&pTree->aValues, (const char *)pValues);
            assert(pValues == &pTree->pPrototypeCreator->values || pEntry);
    
            HtmlFontRelease(pTree, pValues->fFont);
            decrementColorRef(pTree, pValues->cColor);
            decrementColorRef(pTree, pValues->cBackgroundColor);
            decrementColorRef(pTree, pValues->cBorderTopColor);
            decrementColorRef(pTree, pValues->cBorderRightColor);
            decrementColorRef(pTree, pValues->cBorderBottomColor);
            decrementColorRef(pTree, pValues->cBorderLeftColor);
            decrementColorRef(pTree, pValues->cOutlineColor);
            if (pValues->cBoxShadowColor) {
                decrementColorRef(pTree, pValues->cBoxShadowColor);
            }
            decrementGridTrackListRef(pValues->pGridColumns);
            decrementGridTrackListRef(pValues->pGridRows);
            HtmlImageFree(pValues->imReplacementImage);
            HtmlImageFree(pValues->imBackgroundImage);
            HtmlImageFree(pValues->imZoomedBackgroundImage);
            HtmlImageFree(pValues->imListStyleImage);

            decrementCounterListRef(pValues->clCounterIncrement);
            decrementCounterListRef(pValues->clCounterReset);

            if (pEntry) {
                Tcl_DeleteHashEntry(pEntry);
            } 
        }
    }
}

/*
 *---------------------------------------------------------------------------
 *
 * HtmlComputedValuesSetupTables --
 * 
 *     This function is called during widget initialisation to initialise the
 *     three hash-tables used by code in this file:
 *
 *         HtmlTree.aColor
 *         HtmlTree.fontcache.aHash
 *         HtmlTree.aFontFamilies
 *         HtmlTree.aValues
 *
 *     The aColor array is pre-loaded with 16 colors - the colors defined by
 *     the CSS standard. This is because the RGB definitions of these colors in
 *     CSS may be different than Tk's definition. If we preload all 16 and
 *     leave them in the color-cache permanently, we can be sure that the CSS
 *     defintions will always be used.
 *
 *     The fontcache.aHash and aValues hash tables are initialised empty.
 *
 * Results: 
 *
 * Side effects:
 *     None.
 *
 *---------------------------------------------------------------------------
 */
void 
HtmlComputedValuesSetupTables(pTree)
    HtmlTree *pTree;
{
    static struct CssColor {
        char *css;
        char *tk;
    } color_map[] = {
        {"silver",  "#C0C0C0"},
        {"gray",    "#808080"},
        {"white",   "#FFFFFF"},
        {"maroon",  "#800000"},
        {"red",     "#FF0000"},
        {"purple",  "#800080"},
        {"fuchsia", "#FF00FF"},
        {"green",   "#008000"},
        {"lime",    "#00FF00"},
        {"olive",   "#808000"},
        {"yellow",  "#FFFF00"},
        {"navy",    "#000080"},
        {"blue",    "#0000FF"},
        {"teal",    "#008080"},
        {"aqua",    "#00FFFF"}
    };
    int ii;
    Tcl_HashEntry *pEntry;
    Tcl_Interp *interp = pTree->interp;
    Tcl_HashKeyType *pType;
    HtmlColor *pColor;
    int n;

    Tcl_Obj **apFamily;
    Tcl_Size nFamily;
    int dummy;

    pType = HtmlCaseInsenstiveHashType();
    Tcl_InitCustomHashTable(&pTree->aColor, TCL_CUSTOM_TYPE_KEYS, pType);

    pType = HtmlFontKeyHashType();
    Tcl_InitCustomHashTable(&pTree->fontcache.aHash,TCL_CUSTOM_TYPE_KEYS,pType);

    pType = HtmlComputedValuesHashType();
    Tcl_InitCustomHashTable(&pTree->aValues, TCL_CUSTOM_TYPE_KEYS, pType);

    /* Initialise the aFontFamilies hash table. */
    pType = HtmlCaseInsenstiveHashType();
    Tcl_InitCustomHashTable(&pTree->aFontFamilies, TCL_CUSTOM_TYPE_KEYS, pType);
    Tcl_Eval(interp, "font families");
    Tcl_ListObjGetElements(NULL, Tcl_GetObjResult(interp), &nFamily, &apFamily);
    for (ii = 0; ii < nFamily; ii++) {
        Tcl_HashEntry *pEntry = Tcl_CreateHashEntry(
            &pTree->aFontFamilies, Tcl_GetString(apFamily[ii]), &dummy
        );
        Tcl_SetHashValue(pEntry, 0);
       
        /* Note that sometimes the [font families] command returns a list
         * containing duplicate elements. Therefore we cannot "assert(dummy)".
         */
    }
    pEntry = Tcl_CreateHashEntry(&pTree->aFontFamilies, "serif", &dummy);
    Tcl_SetHashValue(pEntry, "Times");
    pEntry = Tcl_CreateHashEntry(&pTree->aFontFamilies, "sans-serif", &dummy);
    Tcl_SetHashValue(pEntry, "Helvetica");
    pEntry = Tcl_CreateHashEntry(&pTree->aFontFamilies, "monospace", &dummy);
    Tcl_SetHashValue(pEntry, "Courier");

    /* Initialise the color table */
    for (ii = 0; ii < sizeof(color_map)/sizeof(struct CssColor); ii++) {
        pColor = (HtmlColor *)HtmlAlloc("HtmlColor", sizeof(HtmlColor));
        pColor->zColor = color_map[ii].css;
        pColor->nRef = 1;
        pColor->xcolor = Tk_GetColor(interp, pTree->tkwin, color_map[ii].tk);
        assert(pColor->xcolor);
        pEntry = Tcl_CreateHashEntry(&pTree->aColor, pColor->zColor, &n);
        assert(pEntry && n);
        Tcl_SetHashValue(pEntry, pColor);
    }

    /* Add the "transparent" color */
    pEntry = Tcl_CreateHashEntry(&pTree->aColor, "transparent", &n);
    assert(pEntry && n);
    pColor = (HtmlColor *)HtmlAlloc("HtmlColor", sizeof(HtmlColor));
    pColor->zColor = "transparent";
    pColor->nRef = 1;
    pColor->xcolor = 0;
    Tcl_SetHashValue(pEntry, pColor);
}

/*
 *---------------------------------------------------------------------------
 *
 * HtmlFontClearCache --
 * 
 *     Assuming there are no valid references to any fonts in the 
 *     font-cache, clean up all fonts at the Tk level. This happens:
 *
 *       (a) when the widget is being destroyed, and
 *       (b) when font-related options change.
 *
 *     If the isReinit argument is non-zero, the hash-table at
 *     HtmlTree.fontcache.aHash is left in a usable (but empty) state.
 *     If isReinit is zero, it is not safe to use the hash table after
 *     this function returns.
 *
 * Results: 
 *     None.
 *
 * Side effects:
 *     None
 *
 *---------------------------------------------------------------------------
 */
void
HtmlFontCacheClear(pTree, isReinit)
    HtmlTree *pTree;
    int isReinit;
{
    HtmlFont *pFont;
    HtmlFont *pNext;

#ifndef NDEBUG
    /* Check there are no valid font references. */
    Tcl_HashSearch search;
    Tcl_HashEntry *pEntry;
    for (
        pEntry = Tcl_FirstHashEntry(&pTree->fontcache.aHash, &search);
        pEntry;
        pEntry = Tcl_NextHashEntry(&search)
    ) {
        pFont = (HtmlFont *)Tcl_GetHashValue(pEntry);
        assert(pFont->nRef == 0);
    }
#endif

    Tcl_DeleteHashTable(&pTree->fontcache.aHash);
    for (pFont = pTree->fontcache.pLruHead; pFont; pFont = pNext) {
        Tk_FreeFont(pFont->tkfont);
        pNext = pFont->pNext;
        HtmlFree(pFont);
    }
    if (isReinit) {
        memset(&pTree->fontcache, 0, sizeof(HtmlFontCache));
        Tcl_InitCustomHashTable(
            &pTree->fontcache.aHash, TCL_CUSTOM_TYPE_KEYS, HtmlFontKeyHashType()
        );
    }
}


void HtmlComputedValuesFreePrototype(pTree)
    HtmlTree *pTree;
{
    if (pTree->pPrototypeCreator) {
        pTree->pPrototypeCreator->values.nRef = 1;
        HtmlComputedValuesRelease(pTree, &pTree->pPrototypeCreator->values);
        HtmlFree(pTree->pPrototypeCreator);
        pTree->pPrototypeCreator = 0;
    }
}

/*
 *---------------------------------------------------------------------------
 *
 * HtmlComputedValuesCleanupTables --
 * 
 *     This function is called during widget destruction to deallocate
 *     resources allocated by HtmlComputedValuesSetupTables(). This should be
 *     called after HtmlComputedValues references have been released (otherwise
 *     an assertion will fail).
 *
 *     Resources are currently:
 *
 *         - The entries in aColor for the 15 CSS defined colors.
 *         - The entry in aColor for "transparent".
 *         - The entries in the font-family table.
 *
 * Results: 
 *     None.
 *
 * Side effects:
 *     Cleans up resources allocated by HtmlComputedValuesSetupTables().
 *
 *---------------------------------------------------------------------------
 */
void 
HtmlComputedValuesCleanupTables(pTree)
    HtmlTree *pTree;
{
    const char **pzCursor;
   
    const char *azColor[] = {
        "silver",
        "gray",
        "white",
        "maroon",
        "red",
        "purple",
        "fuchsia",
        "green",
        "lime",
        "olive",
        "yellow",
        "navy",
        "blue",
        "teal",
        "aqua",
        "transparent",
        0
    };

    HtmlComputedValuesFreePrototype(pTree);

    for (pzCursor = azColor; *pzCursor; pzCursor++) {
        HtmlColor *pColor;
        Tcl_HashEntry *pEntry = Tcl_FindHashEntry(&pTree->aColor, *pzCursor);
        assert(pEntry);
        pColor = (HtmlColor *)Tcl_GetHashValue(pEntry);
        decrementColorRef(pTree, pColor);
    }

    HtmlFontCacheClear(pTree, 0);

    Tcl_DeleteHashTable(&pTree->aFontFamilies);

#ifndef NDEBUG
    /* This code is to assert() that there are no stray entries left in
     * the colors table. If there is, the restrack.c code would catch it
     * eventually, but it's better to dump core here. Memory leaks make
     * me look like a clown!
     */
    assert(dumpColorTable(pTree) == 0);
#endif
}

static Tcl_Obj *
getPropertyObj(pValues, eProp)
    HtmlComputedValues *pValues;
    int eProp;
{
    Tcl_Obj *pValue = 0;
    PropertyDef *pDef;

    /* If the following returns NULL, then the specified property name
     * is a legal one, but not one that Tkhtml3 handles. Return an
     * empty string in this case.
     */
    pDef = getPropertyDef(eProp);
    if (pDef) {
        unsigned char *v = (unsigned char *)pValues;
        switch (pDef->eType) {
            case ENUM: {
                int eValue = (int)*(unsigned char *)(v + pDef->iOffset);
                const char *zValue = HtmlCssConstantToString(eValue);
                pValue = Tcl_NewStringObj(zValue, -1);
                break;
            }

            case COLOR: {
                HtmlColor *pColor = *(HtmlColor **)(v + pDef->iOffset);
                pValue = Tcl_NewStringObj(pColor->zColor, -1);
                break;
            }

            case COUNTERLIST: {
                HtmlCounterList *pCL = *(HtmlCounterList **)(v + pDef->iOffset);
                if (!pCL) {
                    pValue = Tcl_NewStringObj("none", -1);
                } else {
                    int ii;
                    pValue = Tcl_NewObj();
                    for (ii = 0; ii < pCL->nCounter; ii++) {
                        if (ii > 0) {
                            Tcl_AppendToObj(pValue, " ", -1);
                        }
                        Tcl_AppendToObj(pValue, pCL->azCounter[ii], -1);
                        Tcl_AppendToObj(pValue, " ", -1);
                        Tcl_AppendObjToObj(
                            pValue, Tcl_NewIntObj(pCL->anValue[ii])
                        );
                    }
                }
                break;
            }

            case IMAGE: {
                HtmlImage2 *pImage = *(HtmlImage2 **)(v + pDef->iOffset);
                if (pImage) {
                    /* Todo: Might be some character escapin' to do here */
                    pValue = Tcl_NewStringObj("url('", -1);
                    Tcl_AppendToObj(pValue, HtmlImageUrl(pImage), -1);
                    Tcl_AppendToObj(pValue, "')", -1);
                } else {
                    pValue = Tcl_NewStringObj("none", -1);
                }
                break;
            }

            case LENGTH: {
                int iVal = *(int *)(v + pDef->iOffset);
                if (
                    (pDef->setsizemask & SZ_PERCENT) &&
                    (pValues->mask & pDef->mask)
                ) {
                    if (pValues->calcmask & pDef->mask) {
                        char zCalc[64];
                        int iPx = HTML_CALCPCT_PX(iVal);
                        sprintf(zCalc, "calc(%.12g%% %c %dpx)",
                            ((double)HTML_CALCPCT_PCNT(iVal)) / 100.0,
                            (iPx < 0) ? '-' : '+',
                            (iPx < 0) ? -iPx : iPx);
                        pValue = Tcl_NewStringObj(zCalc, -1);
                        break;
                    }
                    pValue = Tcl_NewDoubleObj(((double)iVal) / 100.0);
                    Tcl_AppendToObj(pValue, "%", -1);
                    break;
                } else if (iVal < MAX_PIXELVAL) {
                    switch (iVal) {
                        case PIXELVAL_AUTO:
                            pValue = Tcl_NewStringObj("auto", -1); break;
                        case PIXELVAL_NONE:
                            pValue = Tcl_NewStringObj("none", -1); break;
                        case PIXELVAL_NORMAL:
                            pValue = Tcl_NewStringObj("normal", -1); break;
                    }
                    break;
                }

                /* Fall through for pixel value */
            }

            case BORDERWIDTH: {
                int iWidth = *(int *)(v + pDef->iOffset);
                pValue = Tcl_NewIntObj(iWidth);
                Tcl_AppendToObj(pValue, "px", -1);
                break;
            }

            case AUTOINTEGER: {
                int i = *(int *)(v + pDef->iOffset);
                if (i==PIXELVAL_AUTO) {
                     pValue = Tcl_NewStringObj("auto", 4);
                } else {
                     pValue = Tcl_NewIntObj(i);
                }
                break;
            }

            case CUSTOM: {
                pValue = pDef->xObj(pValues);
                break;
            }
        }
        assert(pValue);

    } else {
        pValue = Tcl_NewStringObj("", -1);
    }

    return pValue;
}

/*
 * Tcl representation of the 'overflow' shorthand (see HtmlNodeGetProperty).
 */
static Tcl_Obj *
overflowShorthandObj(pValues)
    HtmlComputedValues *pValues;
{
    Tcl_Obj *pRet = getPropertyObj(pValues, CSS_PROPERTY_OVERFLOW_X);
    if (pValues->eOverflowX != pValues->eOverflowY) {
        if (Tcl_IsShared(pRet)) pRet = Tcl_DuplicateObj(pRet);
        Tcl_AppendToObj(pRet, " ", -1);
        Tcl_AppendObjToObj(pRet,
            getPropertyObj(pValues, CSS_PROPERTY_OVERFLOW_Y));
    }
    return pRet;
}

/*
 *---------------------------------------------------------------------------
 *
 * HtmlNodeGetProperty --
 *
 *     Obtain a Tcl (string) representation of the computed value of
 *     a specified property.
 *
 * Results: 
 *
 * Side effects:
 *     None.
 *
 *---------------------------------------------------------------------------
 */
int
HtmlNodeGetProperty(interp, pProp, pValues)
    Tcl_Interp *interp;                 /* Interpreter to set result in */
    Tcl_Obj *pProp;                     /* Property name */
    HtmlComputedValues *pValues;        /* Read value from here */
{
    Tcl_Size nProp;
    const char *zProp = Tcl_GetStringFromObj(pProp, &nProp);
    int eProp = HtmlCssPropertyLookup(nProp, zProp);
  
    /* Special case - the "font" property returns the Tk font. This
    ** is so that code implementing replaced objects can do this:
    **
    **     $widget configure -font [$node property font]
    **
    ** Probably in a -stylecmd callback.
    */
    if (eProp == CSS_SHORTCUTPROPERTY_FONT) {
      Tcl_SetResult(interp, pValues->fFont->zFont, TCL_VOLATILE);
      return TCL_OK;
    }

    /* Special case - the "background" shorthand is assembled from its
    ** component properties in the order:
    **
    **     <image> <repeat> <attachment> <position-x> <position-y>
    **
    ** (background-color can be queried separately). Percentage positions
    ** are formatted without a trailing ".0" (e.g. "0%", not "0.0%").
    */
    if (eProp == CSS_SHORTCUTPROPERTY_BACKGROUND) {
        int ii;
        char zBuf[64];
        Tcl_Obj *pRet = getPropertyObj(pValues, CSS_PROPERTY_BACKGROUND_IMAGE);
        Tcl_AppendToObj(pRet, " ", -1);
        Tcl_AppendObjToObj(pRet,
            getPropertyObj(pValues, CSS_PROPERTY_BACKGROUND_REPEAT));
        Tcl_AppendToObj(pRet, " ", -1);
        Tcl_AppendObjToObj(pRet,
            getPropertyObj(pValues, CSS_PROPERTY_BACKGROUND_ATTACHMENT));
        for (ii = 0; ii < 2; ii++) {
            int iVal = ii ? pValues->iBackgroundPositionY
                          : pValues->iBackgroundPositionX;
            HtmlPropMask mask = ii ? PROP_MASK_BACKGROUND_POSITION_Y
                                   : PROP_MASK_BACKGROUND_POSITION_X;
            if (pValues->mask & mask) {
                snprintf(zBuf, sizeof(zBuf), " %.12g%%", ((double)iVal)/100.0);
            } else {
                snprintf(zBuf, sizeof(zBuf), " %dpx", iVal);
            }
            Tcl_AppendToObj(pRet, zBuf, -1);
        }
        Tcl_SetObjResult(interp, pRet);
        return TCL_OK;
    }

    /* Special case - the "overflow" shorthand: a single keyword when
    ** both axes agree (always the case for documents that only use the
    ** shorthand, so pre-longhand host code keeps working), otherwise
    ** "<overflow-x> <overflow-y>".
    */
    if (eProp == CSS_SHORTCUTPROPERTY_OVERFLOW) {
        Tcl_SetObjResult(interp, overflowShorthandObj(pValues));
        return TCL_OK;
    }

    assert(eProp <= CSS_PROPERTY_MAX_PROPERTY);
    if (eProp < 0) {
        Tcl_AppendResult(interp, "no such property: ", zProp, NULL);
        return TCL_ERROR;
    }

    Tcl_SetObjResult(interp, getPropertyObj(pValues, eProp));
    return TCL_OK;
}

int 
HtmlNodeProperties(interp, pValues)
    Tcl_Interp *interp;
    HtmlComputedValues *pValues;
{
    int ii;
    Tcl_Obj *pRet = Tcl_NewObj();
    Tcl_IncrRefCount(pRet);

    for (ii = 0; ii < sizeof(propdef) / sizeof(propdef[0]); ii++) {
        PropertyDef *pDef = &propdef[ii];
        Tcl_ListObjAppendElement(interp, pRet, 
            Tcl_NewStringObj(HtmlCssPropertyToString(pDef->eProp), -1)
        );
        Tcl_ListObjAppendElement(interp, pRet, 
            getPropertyObj(pValues, pDef->eProp)
        );
    }

    /* Special attribute: font. */
    Tcl_ListObjAppendElement(0, pRet, Tcl_NewStringObj("font", -1));
    Tcl_ListObjAppendElement(0,pRet,Tcl_NewStringObj(pValues->fFont->zFont,-1));

    /* Special attribute: the 'overflow' shorthand. */
    Tcl_ListObjAppendElement(0, pRet, Tcl_NewStringObj("overflow", -1));
    Tcl_ListObjAppendElement(0, pRet, overflowShorthandObj(pValues));

    Tcl_SetObjResult(interp, pRet);
    Tcl_DecrRefCount(pRet);
    return TCL_OK;
}

#define HTML_REQUIRE_CONTENT 3
#define HTML_REQUIRE_LAYOUT 2
#define HTML_REQUIRE_PAINT  1
#define HTML_OK     0
int 
HtmlComputedValuesCompare(pV1, pV2) 
    HtmlComputedValues *pV1;
    HtmlComputedValues *pV2;
{
    unsigned char *v1 = (unsigned char *)pV1;
    unsigned char *v2 = (unsigned char *)pV2;
    int ii;

    if (pV1 == pV2) {
        return HTML_OK;
    }

    /* 
     * Check for changes in the following properties:
     *
     *     'counter-reset'
     *     'counter-increment'
     *
     */
    if (
        (!pV1 && (pV2->clCounterIncrement || pV2->clCounterReset)) ||
        (!pV2 && (pV1->clCounterIncrement || pV1->clCounterReset)) ||
        (pV1 && pV2 && pV2->clCounterIncrement != pV1->clCounterIncrement) ||
        (pV1 && pV2 && pV2->clCounterReset != pV1->clCounterReset)
    ) {
        return HTML_REQUIRE_CONTENT;
    }

    /* 
     * Check for changes in the following properties:
     *
     *     '-tkhtml-replacement-image'
     *     'list-style-image'
     *     'font'
     *     'vertical-align'
     */
    if (
        !pV1 || !pV2 ||
        pV1->imReplacementImage != pV2->imReplacementImage ||
        pV1->imListStyleImage != pV2->imListStyleImage     ||
        pV1->fFont != pV2->fFont ||
        pV1->eVerticalAlign != pV2->eVerticalAlign ||
        (!pV1->eVerticalAlign && pV1->iVerticalAlign != pV1->iVerticalAlign)
    ) {
        return HTML_REQUIRE_LAYOUT;
    }

    for (ii = 0; ii < sizeof(propdef) / sizeof(propdef[0]); ii++){
        PropertyDef *pDef = &propdef[ii];
        if (pDef->isNolayout) continue;
        switch (pDef->eType) {

            case ENUM: {
                if (*(v1 + pDef->iOffset) != *(v2 + pDef->iOffset)) {
                    return HTML_REQUIRE_LAYOUT;
                }
                break;
            }

            case BORDERWIDTH:
            case LENGTH: {
                int *pL1 = (int *)(v1 + pDef->iOffset);
                int *pL2 = (int *)(v2 + pDef->iOffset);

                if (
                    *pL1 != *pL2 ||
                    ((pDef->mask & pV1->mask) != (pDef->mask & pV2->mask)) ||
                    ((pDef->mask & pV1->calcmask) !=
                     (pDef->mask & pV2->calcmask))
                ) {
                    return HTML_REQUIRE_LAYOUT;
                }

                break;
            }

            case COLOR:
            case IMAGE:
                break;

            case AUTOINTEGER: {
                int *pI1 = (int *)(v1 + pDef->iOffset);
                int *pI2 = (int *)(v2 + pDef->iOffset);
                if (*pI1 != *pI2) {
                    return HTML_REQUIRE_LAYOUT;
                }
                break;
            }

            case CUSTOM:
                /* TODO */
                break;

            case COUNTERLIST:
                /* TODO */
                break;
        }
    }

    return HTML_REQUIRE_PAINT;
}

