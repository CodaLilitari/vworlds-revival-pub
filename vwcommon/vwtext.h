// vwtext.h : text and values that keep every letter.
//
// V-Worlds is built with 8-bit CStrings. Turning a BSTR into one goes through the Windows code page, and on a machine
// that is set to English a question mark is all that remains of a Cyrillic letter or an emoji. So text that people read
// or write stays wide (BSTR, CComBSTR, CStringW), and is compared here, not as CStrings.

#ifndef __VWTEXT_H
#define __VWTEXT_H

#include <oleauto.h>
#include <string.h>

// The lower case of a letter, for looking names up. It doesn't depend on the language Windows is set to, because
// client and server each keep their own tables of the same names.
inline wchar_t VWToLower(wchar_t c)
{
	if (c < 0x80)
		return (c >= L'A' && c <= L'Z') ? (wchar_t)(c - L'A' + L'a') : c;

	wchar_t lower = c;
	::LCMapStringW(LOCALE_INVARIANT, LCMAP_LOWERCASE, &c, 1, &lower, 1);
	return lower;
}

// Whether two names are the same but for upper and lower case: teapot and Teapot, or the same in any other alphabet.
inline bool SameName(BSTR a, BSTR b)
{
	const UINT n = ::SysStringLen(a);

	if (n != ::SysStringLen(b))
		return false;

	for (UINT i = 0; i < n; i++)
	{
		if (a[i] != b[i] && VWToLower(a[i]) != VWToLower(b[i]))
			return false;
	}
	return true;
}

// Whether two texts have exactly the same characters. No BSTR at all counts as an empty one, as everywhere in COM.
inline bool SameText(BSTR a, BSTR b)
{
	const UINT n = ::SysStringByteLen(a);

	return n == ::SysStringByteLen(b) && (n == 0 || memcmp(a, b, n) == 0);
}

// Whether two pointers lead to the same COM object, whichever of its interfaces they are for.
inline bool SameObject(IUnknown* a, IUnknown* b)
{
	if (a == b)
		return true;
	if (a == NULL || b == NULL)
		return false;

	IUnknown* pa = NULL;
	IUnknown* pb = NULL;

	a->QueryInterface(IID_IUnknown, (void**)&pa);
	b->QueryInterface(IID_IUnknown, (void**)&pb);

	const bool same = pa != NULL && pa == pb;

	if (pa) pa->Release();
	if (pb) pb->Release();
	return same;
}

// Whether two VARIANTs hold the same thing: the same object, the same text to the letter, or an equal number.
//
// This was CComVariant's own == when V-Worlds was written. Today's ATL asks VarCmp instead, which fails for objects
// (so a list never found a thing in it, and nobody could leave a room) and takes different texts for equal where
// the user's language does.
inline bool SameValue(const VARIANT& a, const VARIANT& b)
{
	if (a.vt != b.vt)
		return false;

	switch (a.vt)
	{
	case VT_EMPTY:
	case VT_NULL:
		return true;

	case VT_DISPATCH:
	case VT_UNKNOWN:
		return SameObject(a.punkVal, b.punkVal);

	case VT_BSTR:
		return SameText(a.bstrVal, b.bstrVal);

	default:
		return ::VarCmp(const_cast<VARIANT*>(&a), const_cast<VARIANT*>(&b), LOCALE_INVARIANT, 0) == (HRESULT)VARCMP_EQ;
	}
}

#endif // __VWTEXT_H
