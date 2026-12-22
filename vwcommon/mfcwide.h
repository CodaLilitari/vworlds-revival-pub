// mfcwide.h : for MFC programs that are built for 8-bit text, but take and show every letter.

#ifndef MFCWIDE_H
#define MFCWIDE_H

#include <afxwin.h>
#include <afxpriv.h>	// WM_KICKIDLE

// What CWinThread::PumpMessage does, with the messages as Windows has them. MFC's own turns every letter that is typed
// into the system's old code page, even for a window that takes them all, such as Internet Explorer's.
inline BOOL PumpWideMessage()
{
	MSG* pMsg = &AfxGetThreadState()->m_msgCur;
	if (!::GetMessageW(pMsg, NULL, 0, 0))
		return FALSE;
	if (pMsg->message != WM_KICKIDLE && !AfxPreTranslateMessage(pMsg))
	{
		::TranslateMessage(pMsg);
		::DispatchMessageW(pMsg);
	}
	return TRUE;
}

// An edit control for every letter. MFC's CEdit is an 8-bit window in such a program, and draws with the system's old
// code page whatever the program's own one is. This is a wide window, which MFC doesn't hook.
class CTextBox
{
public:
	CTextBox() : m_hWnd(NULL) {}

	BOOL Create(DWORD dwStyle, const CRect& rc, CWnd* pParent, UINT nID, CFont* pFont)
	{
		m_hWnd = ::CreateWindowExW(0, L"EDIT", L"", dwStyle, rc.left, rc.top, rc.Width(), rc.Height(),
								   pParent->GetSafeHwnd(), (HMENU)(UINT_PTR) nID, AfxGetInstanceHandle(), NULL);
		if (m_hWnd && pFont)
			::SendMessageW(m_hWnd, WM_SETFONT, (WPARAM)(HFONT) *pFont, TRUE);
		return m_hWnd != NULL;
	}

	void SetText(const CStringW& str)
	{
		::SetWindowTextW(m_hWnd, str);
	}

	CStringW GetText() const
	{
		CStringW str;
		const int cch = ::GetWindowTextLengthW(m_hWnd);
		::GetWindowTextW(m_hWnd, str.GetBuffer(cch), cch + 1);
		str.ReleaseBuffer();
		return str;
	}

	void ScrollToEnd()
	{
		::SendMessageW(m_hWnd, EM_LINESCROLL, 0, ::SendMessageW(m_hWnd, EM_GETLINECOUNT, 0, 0));
	}

	void MoveWindow(int x, int y, int cx, int cy)
	{
		if (m_hWnd)
			::MoveWindow(m_hWnd, x, y, cx, cy, TRUE);
	}

	HWND m_hWnd;
};

#endif // MFCWIDE_H
