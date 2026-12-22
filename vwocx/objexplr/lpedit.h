// Copyright © 2000 Microsoft Corporation.  All rights reserved.
// In installing/viewing this source code, you agree to the terms of the
// Microsoft Research Source License (MSRSL) included in the root of this source tree
// and available from http://www.vworlds.org/license.asp.

// LPEdit.h : header file
//

/////////////////////////////////////////////////////////////////////////////
// CLPEdit window

class CEditorListCtrl;

class CLPEdit : public CEdit
{
// Construction
public:
	CLPEdit(CString strValue, RECT rect, CEditorListCtrl *plc);
	void GotReturn();
	void Cancel();

// Attributes
public:
	CString m_strNew;

protected:
	CEditorListCtrl *m_pListCtrl;
	BOOL			m_bCanceled;

// Operations
public:

// Overrides
	// ClassWizard generated virtual function overrides
	//{{AFX_VIRTUAL(CLPEdit)
	public:
	virtual BOOL PreTranslateMessage(MSG* pMsg);
	//}}AFX_VIRTUAL

// Implementation
public:
	virtual ~CLPEdit();

protected:
	static LRESULT CALLBACK EditProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR, DWORD_PTR dwThis);
};

/////////////////////////////////////////////////////////////////////////////
