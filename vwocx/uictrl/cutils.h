// Copyright © 2000 Microsoft Corporation.  All rights reserved.
// In installing/viewing this source code, you agree to the terms of the
// Microsoft Research Source License (MSRSL) included in the root of this source tree
// and available from http://www.vworlds.org/license.asp.

#ifndef _VWCONT_UTILS_
#define _VWCONT_UTILS_

#include <vwobject.h>
#include <afxcmn.h>
#include <afxtempl.h>
#include <propbase.h>

typedef CVWComPtr<IThing, NULL, &IID_IThing> CThingPtr;
typedef CVWComPtr<IPropertyList, NULL,&IID_IPropertyList> CPropertyListPtr;

typedef IThing* PTHING;

#define JUMPONFAIL( hr, label ) \
	if (FAILED(hr)) goto label;


HRESULT AppendSubMenu( IWorld * pWorld, BSTR bstrName, IPropertyList *pMenu, IPropertyList *pSubMenu );
HRESULT AppendSeparator(IWorld * pWorld, IPropertyList * pList );

// Puts a row with a name and a picture at the top of a list. CListCtrl::InsertItem takes 8-bit text, but the control
// behind it knows Unicode, so names go in as they were written.
inline int InsertRow(CListCtrl &list, BSTR bstrName, int nImage)
{
	LVITEMW item;

	memset(&item, 0, sizeof(item));
	item.mask = LVIF_TEXT | LVIF_IMAGE;
	item.pszText = bstrName ? bstrName : const_cast<LPWSTR>(L"");
	item.iImage = nImage;
	return (int)list.SendMessage(LVM_INSERTITEMW, 0, (LPARAM)&item);
}



#endif