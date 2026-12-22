// Copyright © 2000 Microsoft Corporation.  All rights reserved.
// In installing/viewing this source code, you agree to the terms of the
// Microsoft Research Source License (MSRSL) included in the root of this source tree
// and available from http://www.vworlds.org/license.asp.

// LPEdit.cpp : implementation file
//

#include "stdafx.h"
#include "objexplr.h"
#include "EdLstCtl.h"
#include "LPEdit.h"

#ifdef _DEBUG
#define new DEBUG_NEW
#undef THIS_FILE
static char THIS_FILE[] = __FILE__;
#endif

/////////////////////////////////////////////////////////////////////////////
// CLPEdit

CLPEdit::CLPEdit(CString strValue, RECT rect, CEditorListCtrl *plc)
{
	CFont *pFont = NULL;

	m_strNew = strValue;
	m_pListCtrl = plc;
	m_bCanceled = FALSE;

	pFont = plc->GetFont();

	// A wide window, so that it takes and shows every letter. MFC would hook it as an 8-bit one, which draws with the
	// system's old code page; so MFC only knows of it, and its events come through EditProc.
	HWND hWnd = ::CreateWindowExW(0, L"EDIT", CStringW(m_strNew), WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL,
								  rect.left, rect.top, rect.right - rect.left, rect.bottom - rect.top,
								  plc->GetSafeHwnd(), (HMENU) (UINT_PTR) 213, AfxGetInstanceHandle(), NULL);
	if (hWnd && Attach(hWnd))
	{
		::SetWindowSubclass(m_hWnd, EditProc, 0, (DWORD_PTR) this);

		ShowWindow(SW_SHOWNORMAL);
		if (pFont)
			SetFont(pFont);

		EnableWindow();
		SetLimitText(256);

		SetFocus();
		SetSel(0,-1);
	}
}

CLPEdit::~CLPEdit()
{
	HWND hWnd = Detach();

	if (hWnd)
	{
		::RemoveWindowSubclass(hWnd, EditProc, 0);
		::DestroyWindow(hWnd);
	}
}

/////////////////////////////////////////////////////////////////////////////
// CLPEdit message handlers

// The control may be gone after GotReturn and CancelEditing.
LRESULT CALLBACK CLPEdit::EditProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR, DWORD_PTR dwThis)
{
	AFX_MANAGE_STATE(AfxGetStaticModuleState());

	CLPEdit *pThis = (CLPEdit *) dwThis;

	if (message == WM_KEYDOWN && wParam == VK_RETURN)
	{
		pThis->GotReturn();
		return 0;
	}
	if (message == WM_KEYDOWN && wParam == VK_ESCAPE)
	{
		pThis->Cancel();
		return 0;
	}

	if (message == WM_NCDESTROY)
	{
		::RemoveWindowSubclass(hWnd, EditProc, 0);
		pThis->Detach();
	}

	const LRESULT lResult = ::DefSubclassProc(hWnd, message, wParam, lParam);

	if (message == WM_KILLFOCUS && !pThis->m_bCanceled)
		pThis->GotReturn();

	return lResult;
}

void CLPEdit::Cancel()
{
	m_bCanceled = TRUE;
	m_pListCtrl->CancelEditing();
}

void CLPEdit::GotReturn()
{
	CStringW strNew;
	const int cch = ::GetWindowTextLengthW(m_hWnd);

	::GetWindowTextW(m_hWnd, strNew.GetBuffer(cch), cch + 1);
	strNew.ReleaseBuffer();
	m_strNew = strNew;
	m_bCanceled = TRUE;
	m_pListCtrl->DoneEditing(m_strNew);
}

BOOL CLPEdit::PreTranslateMessage(MSG* pMsg) 
{
	if (pMsg->message == WM_KEYDOWN)
	{
		if (pMsg->wParam == VK_RETURN)
		{
			GotReturn();
			return TRUE;
		}
		if (pMsg->wParam == VK_ESCAPE)
		{
			Cancel();
			return TRUE;
		}
	}

	return CEdit::PreTranslateMessage(pMsg);
}
