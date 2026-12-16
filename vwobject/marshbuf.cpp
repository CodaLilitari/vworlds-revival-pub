// Copyright � 2000 Microsoft Corporation.  All rights reserved.
// In installing/viewing this source code, you agree to the terms of the
// Microsoft Research Source License (MSRSL) included in the root of this source tree
// and available from http://www.vworlds.org/license.asp.

// MarshBuf.cpp : Implementation of CfooApp and DLL registration.

#include "stdafx.h"
#include <vwobject.h>
#include "..\vwcomm\commobj.h"
#include "marshbuf.h"
#include <io.h>
#include <limits.h>
#include <new>

#define USE_ATOM_COMPRESSION

/////////////////////////////////////////////////////////////////////////////
// ErrorInfo stuff

STDMETHODIMP CMarshallBufferObject::InterfaceSupportsErrorInfo(REFIID riid)
{
	static const IID* arr[] = 
	{
		&IID_IMarshallBuffer,
	};

	for (int i=0;i<sizeof(arr)/sizeof(arr[0]);i++)
	{
		if (InlineIsEqualGUID(*arr[i],riid))
			return S_OK;
	}
	return S_FALSE;
}

STDMETHODIMP CUnMarshallBufferObject::InterfaceSupportsErrorInfo(REFIID riid)
{
	static const IID* arr[] = 
	{
		&IID_IUnMarshallBuffer,
	};

	for (int i=0;i<sizeof(arr)/sizeof(arr[0]);i++)
	{
		if (InlineIsEqualGUID(*arr[i],riid))
			return S_OK;
	}
	return S_FALSE;
}

/////////////////////////////////////////////////////////////////////////////
//
STDMETHODIMP CUnMarshallBufferObject::CopyTo(unsigned char* pbytes, DWORD lval)
{
	if (lval > vwguard::kMarshBufMaxBytes)
		return E_INVALIDARG;
	if (lval > 0 && pbytes == NULL)
		return E_INVALIDARG;

	try
	{
		// NOTE: truncate any previous payload and begin writing at start
		m_marshFile.SetLength(0);
		m_marshFile.SeekToBegin();

		if (lval > 0)
			m_marshFile.Write(pbytes, (UINT)lval);

		// NOTE: want to begin reading from buffer at start
		m_marshFile.SeekToBegin();
	}
	catch (CFileException* e)
	{
		TRACE("CUnMarshallBufferObject::CopyTo: caught CFileException\n");
		e->Delete();
		return VWOBJECT_E_FILEEXCEPTION;
	}

	return S_OK;
}

STDMETHODIMP CUnMarshallBufferObject::get_ClassID(CLSID* pclsid)
{
	if (pclsid == NULL)
		return E_POINTER;

	HRESULT hr = S_OK;

	// REVIEW: marshalling actual values should give better compression
	//    unsigned long Data1;
	//    unsigned short Data2;
	//    unsigned short Data3;
	//    unsigned char Data4[8];

	hr = get_ULong(&pclsid->Data1);
	if (FAILED(hr))
		return hr;

	hr = get_UShort(&pclsid->Data2);
	if (FAILED(hr))
		return hr;

	hr = get_UShort(&pclsid->Data3);
	if (FAILED(hr))
		return hr;

	hr = get_Bytes(pclsid->Data4, 8);

	return hr;
}

STDMETHODIMP CUnMarshallBufferObject::get_Byte(unsigned char* bval)
{
	if (bval == NULL)
		return E_POINTER;
	return get_Bytes(bval, sizeof(unsigned char));
}

STDMETHODIMP CUnMarshallBufferObject::get_Bytes(unsigned char* pbytes, long lval)
{
	if (lval < 0)
		return E_INVALIDARG;
	if (lval == 0)
		return S_OK;
	if (pbytes == NULL)
		return E_POINTER;
	if ((DWORD)lval > vwguard::kMarshBufMaxBytes)
		return VWOBJECT_E_FILEREADERROR;

	try
	{
		if ((ULONGLONG)(DWORD)lval > RemainingBytes())
			return VWOBJECT_E_FILEREADERROR;

		UINT nActual = 0;
		nActual = m_marshFile.Read(pbytes, (UINT)lval);

		if (nActual != (UINT)lval)
		{
			TRACE("CUnMarshallBufferObject::get_Bytes: failed to read correct number of bytes, actual %u, requested %ld\n", nActual, lval);
			return VWOBJECT_E_FILEREADERROR;
		}
	}
	catch (CFileException* e)
	{
		TRACE("CUnMarshallBufferObject::get_Bytes: caught CFileException\n");
		e->Delete();
		return VWOBJECT_E_FILEEXCEPTION;
	}

	return S_OK;
}

STDMETHODIMP CUnMarshallBufferObject::get_Boolean(VARIANT_BOOL* pboolval)
{
	HRESULT hr = S_OK;
	unsigned char bval;

	ASSERT(pboolval);
	if (pboolval == NULL)
	{
		TRACE("CUnMarshallBufferObject::get_Boolean: outgoing pointer (VARIANT_BOOL*) is NULL\n");
		return E_POINTER;
	}

	*pboolval = VARIANT_FALSE;

	hr = get_UChar(&bval);
	if (FAILED(hr))
		return hr;

	*pboolval = (bval) ? VARIANT_TRUE : VARIANT_FALSE;

	return S_OK;
}

STDMETHODIMP CUnMarshallBufferObject::get_String(BSTR* pbstr)
{
	HRESULT hr = S_OK;
	int len;

	ASSERT(pbstr);
	if (pbstr == NULL)
	{
		TRACE("CUnMarshallBufferObject::get_String: outgoing pointer (BSTR*) is NULL\n");
		return E_POINTER;
	}

	*pbstr = NULL;

	hr = get_Int(&len);
	if (FAILED(hr))
		return hr;

	// NULL string or empty string BLOB
	if (len == 0)
	{
		CComBSTR bstr("");

		// return empty string
		*pbstr = bstr.Detach();
	}
#ifdef USE_ATOM_COMPRESSION
	// well-known string - lookup in string map
	else if (len < 0)
	{
		if (len == INT_MIN)
			return VWOBJECT_E_FILEREADERROR;

		int iAtom = -len;
		CComBSTR bstr;

		if (!CVWCommObject::m_stringMap.Lookup(iAtom, (CBSTRAdapt<CComBSTR>&)bstr))
		{
			TRACE("CUnMarshallBufferObject::get_String: unknown atom %d\n", iAtom);
			return E_FAIL; // VWOBJECT_E_INVALIDATOM;
		}

//		TRACE("CUnMarshallBufferObject::get_String: atom %d, string %s\n", iAtom, CString(bstr));

		*pbstr = bstr.Detach();
	}
#endif
	else
	{
		// Reject lengths beyond cap or exceeding remaining wire bytes
		// (each encoded UTF-16 code unit takes at least 1 byte).
		if (len < 0 ||
		    (DWORD)len > vwguard::kMarshBufMaxStringChars ||
		    (ULONGLONG)(DWORD)len > RemainingBytes())
		{
			return VWOBJECT_E_FILEREADERROR;
		}

		BSTR bstr = ::SysAllocStringLen(NULL, (UINT)len);  // the allocation null terminates this puppy

		if (!bstr)
			return E_OUTOFMEMORY; // mem allocation error

		for (int i = 0; i < len && SUCCEEDED(hr); i++)
			hr = get_UShort(reinterpret_cast<unsigned short*>(&bstr[i]));

		if (FAILED(hr))
		{
			::SysFreeString(bstr);
			*pbstr = NULL;
			return hr;
		}

		*pbstr = bstr;
	}

	return hr;
}

STDMETHODIMP CUnMarshallBufferObject::get_BLOB(BSTR* pblob)
{
	HRESULT hr = S_OK;
	unsigned int len = 0;

	ASSERT(pblob);
	if (pblob == NULL)
	{
		TRACE("CUnMarshallBufferObject::get_BLOB: outgoing pointer (BSTR*) is NULL\n");
		return E_POINTER;
	}

	*pblob = NULL;

	hr = get_UInt(&len);
	if (FAILED(hr))
		return hr;
	else if (len == 0)
		*pblob = NULL;
	else
	{
		if (len > vwguard::kMarshBufMaxBlobBytes || (ULONGLONG)len > RemainingBytes())
			return VWOBJECT_E_FILEREADERROR;

		BSTR blob = ::SysAllocStringByteLen(NULL, len);

		if (!blob)
			return E_OUTOFMEMORY;

		hr = get_Bytes((unsigned char *)blob, (long)len);
		if (FAILED(hr))
		{
			::SysFreeString(blob);
			*pblob = NULL;
			return hr;
		}

		*pblob = blob;
	}

	return S_OK;
}

STDMETHODIMP CUnMarshallBufferObject::get_UChar(unsigned char* pucval)
{
	HRESULT hr = S_OK;
	unsigned int uival;

	ASSERT(pucval);
	if (pucval == NULL)
	{
		TRACE("CUnMarshallBufferObject::get_UChar: outgoing pointer (unsigned char*) is NULL\n");
		return E_POINTER;
	}

	*pucval = 0;

	hr = get_UInt(&uival);
	if (FAILED(hr))
		return hr;

	*pucval = uival;

	return hr;
}

STDMETHODIMP CUnMarshallBufferObject::get_UShort(unsigned short* pusval)
{
	HRESULT hr = S_OK;
	unsigned int uival;

	ASSERT(pusval);
	if (pusval == NULL)
	{
		TRACE("CUnMarshallBufferObject::get_UShort: outgoing pointer (unsigned short*) is NULL\n");
		return E_POINTER;
	}

	*pusval = 0;

	hr = get_UInt(&uival);
	if (FAILED(hr))
		return hr;

	*pusval = uival;

	return hr;
}

STDMETHODIMP CUnMarshallBufferObject::get_Short(short* psval)
{
	HRESULT hr = S_OK;
	int ival;

	ASSERT(psval);
	if (psval == NULL)
	{
		TRACE("CUnMarshallBufferObject::get_Short: outgoing pointer (short*) is NULL\n");
		return E_POINTER;
	}

	*psval = 0;

	hr = get_Int(&ival);
	if (FAILED(hr))
		return hr;

	*psval = ival;

	return hr;
}

STDMETHODIMP CUnMarshallBufferObject::get_Float(float* pfval)
{
	if (pfval == NULL)
		return E_POINTER;
	return get_Bytes((unsigned char*)pfval, sizeof(float));
}

STDMETHODIMP CUnMarshallBufferObject::get_Double(double* pdval)
{
	if (pdval == NULL)
		return E_POINTER;
	return get_Bytes((unsigned char*)pdval, sizeof(double));
}

STDMETHODIMP CUnMarshallBufferObject::get_UInt(unsigned int* puival)
{
	HRESULT hr = S_OK;
	unsigned char c = 0;

	ASSERT(puival);
	if (puival == NULL)
	{
		TRACE("CUnMarshallBufferObject::get_UInt: outgoing pointer (unsigned int*) is NULL\n");
		return E_POINTER;
	}

	*puival = 0;

	unsigned int acc = 0;
	for (unsigned int i = 0; i < vwguard::kMarshBufMaxVarUIntBytes; i++)
	{
		hr = get_Byte(&c);
		if (FAILED(hr))
			return hr;
		if (acc > (0xFFFFFFFFu >> 7))
			return VWOBJECT_E_FILEREADERROR;
		acc = (acc << 7) | (unsigned int)(c & 0x7Fu);
		if (c >= 128)
		{
			*puival = acc;
			return S_OK;
		}
	}

	return VWOBJECT_E_FILEREADERROR;
}

STDMETHODIMP CUnMarshallBufferObject::get_Int(int* pival)
{
	HRESULT hr = S_OK;
	unsigned int uival = 0;

	ASSERT(pival);
	if (pival == NULL)
	{
		TRACE("CUnMarshallBufferObject::get_Int: outgoing pointer (int*) is NULL\n");
		return E_POINTER;
	}

	*pival = 0;

	hr = get_UInt(&uival);
	if (FAILED(hr))
		return hr;

	*pival = vwguard::DecodeZigZagInt32(uival);

	return hr;
}

STDMETHODIMP CUnMarshallBufferObject::get_ULong(unsigned long* pulval)
{
	ASSERT(sizeof(unsigned int) == sizeof(unsigned long));
	
	return get_UInt((unsigned int*)pulval);
}

STDMETHODIMP CUnMarshallBufferObject::get_Long(long* plval)
{
	ASSERT(sizeof(int) == sizeof(long));

	return get_Int((int*)plval);
}

STDMETHODIMP CMarshallBufferObject::put_ClassID(REFCLSID clsid)
{
	HRESULT hr = S_OK;

	// REVIEW: marshalling actual values should give better compression
	//    DWORD Data1;
	//    WORD Data2;
	//    WORD Data3;
	//    BYTE Data4[8];

	hr = put_ULong(clsid.Data1);
	if (FAILED(hr))
		return hr;

	hr = put_UShort(clsid.Data2);
	if (FAILED(hr))
		return hr;

	hr = put_UShort(clsid.Data3);
	if (FAILED(hr))
		return hr;

	hr = put_Bytes((unsigned char *)clsid.Data4, 8);

	return hr;
}

STDMETHODIMP CMarshallBufferObject::put_Byte(unsigned char bval)
{
	// NOTE: inlining for performance

	try
	{
		if (m_marshFile.GetPosition() >= vwguard::kMarshBufMaxBytes)
			return E_OUTOFMEMORY;
		m_marshFile.Write(&bval, sizeof(unsigned char));
	}
	catch (CFileException* e)
	{
		TRACE("CMarshallBufferObject::put_Byte: caught CFileException\n");
		e->Delete();
		return VWOBJECT_E_FILEEXCEPTION;
	}

	return S_OK;
}

STDMETHODIMP CMarshallBufferObject::put_Bytes(unsigned char* pbytes, long lval)
{
	if (lval < 0)
		return E_INVALIDARG;
	if (lval == 0)
		return S_OK;

	ASSERT(pbytes);
	if (pbytes == NULL)
	{
		TRACE("CMarshallBufferObject::put_Bytes: incoming argument (unsigned char*) is NULL\n");
		return E_INVALIDARG;
	}

	if ((DWORD)lval > vwguard::kMarshBufMaxBytes)
		return E_INVALIDARG;

	try
	{
		ULONGLONG ullPos = m_marshFile.GetPosition();
		if (ullPos > vwguard::kMarshBufMaxBytes ||
		    (ULONGLONG)(DWORD)lval > vwguard::kMarshBufMaxBytes - ullPos)
			return E_OUTOFMEMORY;
		m_marshFile.Write(pbytes, (UINT)lval);
	}
	catch (CFileException* e)
	{
		TRACE("CMarshallBufferObject::put_Bytes: caught CFileException\n");
		e->Delete();
		return VWOBJECT_E_FILEEXCEPTION;
	}

	return S_OK;
}

STDMETHODIMP CMarshallBufferObject::put_Boolean(VARIANT_BOOL boolval)
{
	return put_UChar((boolval == VARIANT_TRUE) ? 0x1 : 0x0);
}

STDMETHODIMP CMarshallBufferObject::put_String(BSTR bstr, VARIANT_BOOL bCompress)
{
	HRESULT hr = S_OK;
	int iAtom = 0;
	UINT ulen = (bstr != NULL) ? ::SysStringLen(bstr) : 0;
	if (ulen > vwguard::kMarshBufMaxStringChars)
		return E_INVALIDARG;
	int len = (int)ulen;

	// NULL string or empty string
	if (len == 0)
	{
		hr = put_Int(0);
		if (FAILED(hr))
			return hr;
	}
#ifdef USE_ATOM_COMPRESSION
	// well-known string - lookup in atom map
	else if (bCompress == VARIANT_TRUE && CVWCommObject::m_atomMap.Lookup(bstr, iAtom))
	{
		ASSERT(iAtom != 0);

//		TRACE("CMarshallBufferObject::put_String: atom %d, string %s\n", iAtom, CString(bstr));

		hr = put_Int(-iAtom);
		if (FAILED(hr))
			return hr;
	}
#endif
	else
	{
#ifdef _DEBUG
//		TRACE("CMarshallBufferObject::put_String: unknown string %s\n", CString(bstr));
#endif

		hr = put_Int(len);
		if (FAILED(hr))
			return hr;

		for (int i = 0; (i<len) && SUCCEEDED(hr); i++)
			hr = put_UShort(bstr[i]);
	}

	return hr;
}

STDMETHODIMP CMarshallBufferObject::put_Float(float fval)
{
	return put_Bytes((unsigned char*)&fval, sizeof(float));
}

STDMETHODIMP CMarshallBufferObject::put_Double(double dval)
{
	return put_Bytes((unsigned char*)&dval, sizeof(double));
}

STDMETHODIMP CMarshallBufferObject::put_UChar(unsigned char ucval)
{
	return put_UInt(ucval);
}

STDMETHODIMP CMarshallBufferObject::put_UShort(unsigned short usval)
{
	return put_UInt(usval);
}

STDMETHODIMP CMarshallBufferObject::put_Short(short sval)
{
	return put_Int(sval);
}

STDMETHODIMP CMarshallBufferObject::put_UInt(unsigned int uival)
{
	HRESULT hr = S_OK;
	unsigned char bval;

	if (uival >= 128*128*128*128)
	{
		bval = (uival >> 28) & 0x0F;
		hr = put_Byte(bval);
		if (FAILED(hr))
			return hr;
	}

	if (uival >= 128*128*128)		
	{
		bval = (uival >> 21) & 0x7F;
		hr = put_Byte(bval);
		if (FAILED(hr))
			return hr;
	}

	if (uival >= 128*128)			
	{
		bval = (uival >> 14) & 0x7F;
		hr = put_Byte(bval);
		if (FAILED(hr))
			return hr;
	}

	if (uival >= 128)				
	{
		bval = (uival >> 7 ) & 0x7F;
		hr = put_Byte(bval);
		if (FAILED(hr))
			return hr;
	}
								
	bval = (uival & 0x7F) | 128;
	hr = put_Byte(bval);

	return hr;
}

STDMETHODIMP CMarshallBufferObject::put_Int(int ival)
{
	return put_UInt(vwguard::EncodeZigZagInt32(ival));
}

STDMETHODIMP CMarshallBufferObject::put_ULong(unsigned long ulval)
{
	ASSERT(sizeof(unsigned int) == sizeof(unsigned long));

	return put_UInt(ulval);
}

STDMETHODIMP CMarshallBufferObject::put_Long(long lval)
{
	ASSERT(sizeof(int) == sizeof(long));

	return put_Int(lval);
}

STDMETHODIMP CMarshallBufferObject::put_BLOB(BSTR blobval)
{
	HRESULT hr;

	// length
	DWORD	len = (blobval != NULL) ? ::SysStringByteLen(blobval) : 0;
	if (len > vwguard::kMarshBufMaxBlobBytes)
		return E_INVALIDARG;
	hr = put_UInt(len);
	if (FAILED(hr))
		return hr;

	if (blobval)
		return put_Bytes((unsigned char *)blobval, len);
	else
		return S_OK;
}

STDMETHODIMP CMarshallBufferObject::CopyFrom(unsigned char* pbytes, DWORD lval)
{
	if (lval == 0)
		return S_OK;
	if (pbytes == NULL)
		return E_POINTER;

	try
	{
		// NOTE: start copying at start
		m_marshFile.SeekToBegin();

		if ((ULONGLONG)lval > m_marshFile.GetLength())
		{
			m_marshFile.SeekToBegin();
			return VWOBJECT_E_FILEREADERROR;
		}

		UINT nActual = m_marshFile.Read(pbytes, (UINT)lval);

		// NOTE: reset file ptr to beginning
		m_marshFile.SeekToBegin();

		if (nActual != (UINT)lval)
			return VWOBJECT_E_FILEREADERROR;
	}
	catch (CFileException* e)
	{
		TRACE("CMarshallBufferObject::CopyFrom: caught CFileException\n");
		e->Delete();
		return VWOBJECT_E_FILEEXCEPTION;
	}

	return S_OK;
}

STDMETHODIMP CUnMarshallBufferObject::ReadFromDisk(BSTR bstrFilename)
{	
	CString strFilename(bstrFilename);
	DWORD lSize = 0;
	HRESULT hr = S_OK;
	DWORD lReadSize;
	unsigned char* pbuffer = NULL;
	VARIANT_BOOL bExists;
	CFile file;

	// force lowercase
	strFilename.MakeLower();

	// if it doesn't have file extension, add it
	if (strFilename.Find(".vwc") == -1)
		strFilename += ".vwc";

	bExists = (_access(strFilename, 0) == 0) ? VARIANT_TRUE : VARIANT_FALSE;

	// if the file doesn't exist or overwrite is VARIANT_TRUE, create it and call OnCreateWorld
	if (bExists == VARIANT_FALSE)
	{
#ifdef _DEBUG
		TRACE("CMarshallBufferObject::ReadFromDisk: file (%s) doesn't exist\n", CString(bstrFilename));
#endif
		hr = VWOBJECT_E_FILEREADERROR;
		goto ERROR_ENCOUNTERED;
	}

	// file exists, open and process it

	// open log file
	if (!file.Open(	strFilename, 
					CFile::modeCreate		|	
					CFile::modeNoTruncate	|
					CFile::modeReadWrite	|
					CFile::shareExclusive	|
					CFile::typeBinary ))
	{
#ifdef _DEBUG
		TRACE("CMarshallBufferObject::ReadFromDisk: file (%s) doesn't exist\n", CString(bstrFilename));
#endif
		hr = VWOBJECT_E_FILEREADERROR;
		goto ERROR_ENCOUNTERED;
	}

	// read header byte (stop if eof)
	lReadSize = file.Read(&lSize, sizeof(lSize));
	if (lReadSize == 0)
	{
#ifdef _DEBUG
		TRACE("CMarshallBufferObject::ReadFromDisk: failed to read header\n");
#endif
		hr = VWOBJECT_E_FILEREADERROR;
		goto ERROR_ENCOUNTERED;
	}

	if (lReadSize != sizeof(lSize))
	{
#ifdef _DEBUG
		TRACE("CMarshallBufferObject::ReadFromDisk: incorrect header\n");
#endif
		hr = VWOBJECT_E_FILEREADERROR;
		goto ERROR_ENCOUNTERED;
	}

	// Validate length prefix against cap and actual remaining file size
	{
		ULONGLONG ullFileLen = file.GetLength();
		if (lSize > vwguard::kMarshBufMaxBytes ||
		    ullFileLen < sizeof(lSize) ||
		    (ULONGLONG)lSize > ullFileLen - sizeof(lSize))
		{
			hr = VWOBJECT_E_FILEREADERROR;
			goto ERROR_ENCOUNTERED;
		}
	}

	if (lSize == 0)
	{
		hr = CopyTo(NULL, 0);
		goto ERROR_ENCOUNTERED;
	}

	// allocate memory
	pbuffer = new (std::nothrow) BYTE[lSize];
	if (pbuffer == NULL)
	{
		hr = E_OUTOFMEMORY;
		goto ERROR_ENCOUNTERED;
	}

	// read
	lReadSize = file.Read(pbuffer, lSize);
	if (lReadSize != lSize)
	{	
#ifdef _DEBUG
		TRACE("CMarshallBufferObject::ReadFromDisk: failed to read data\n");
#endif
		hr = VWOBJECT_E_FILEREADERROR;
		goto ERROR_ENCOUNTERED;
	}

	// attach the buffer to the Object memory
	hr = CopyTo(pbuffer, lSize);

ERROR_ENCOUNTERED:
	if (pbuffer)
		delete [] pbuffer;

	return hr;
}

STDMETHODIMP CMarshallBufferObject::WriteToDisk(BSTR bstrFilename)
{
	HRESULT hr = S_OK;
	CString strFilename(bstrFilename);
	CString strBackup = strFilename + ".bak";
	VARIANT_BOOL bExists = (_access(strBackup, 0) == 0) ? VARIANT_TRUE : VARIANT_FALSE;
	DWORD lSize = 0;
	unsigned char* pbuffer = NULL;
	CFile file;

	// kill off backup if it exists
	if (bExists == VARIANT_TRUE)
	{
		TRY
		{
			CFile::Remove( strBackup );
		}
		CATCH( CFileException, e )
		{
			// no-op
		}
		END_CATCH
	}

	// rename current db to backup
	TRY
	{
		CFile::Rename( strFilename, strBackup );
	}
	CATCH( CFileException, e )
	{
	}
	END_CATCH

	// create log file
	if (!file.Open(	strFilename, 
					CFile::modeCreate		|	
					CFile::modeReadWrite	|
					CFile::shareExclusive	|
					CFile::typeBinary ))
	{
		hr = VWOBJECT_E_FILEEXCEPTION;
		goto ERROR_ENCOUNTERED;
	}

	// The on-disk header is a DWORD length; refuse rather than wrap.
	ULONGLONG ullLength = m_marshFile.GetLength();
	if (ullLength > 0xFFFFFFFF)
	{
		hr = VWOBJECT_E_FILEEXCEPTION;
		goto ERROR_ENCOUNTERED;
	}
	lSize = (DWORD)ullLength;

	if (lSize > 0)
	{
		// allocate memory
		pbuffer = new (std::nothrow) BYTE[lSize];
		if (pbuffer == NULL)
		{
			hr = E_OUTOFMEMORY;
			goto ERROR_ENCOUNTERED;
		}

		// copy marshbuf so we can write it to disk
		hr = CopyFrom(pbuffer, lSize);
		if (FAILED(hr))
			goto ERROR_ENCOUNTERED;
	}

	// write out the length of the buffer and the buffer itself
	file.Write(&lSize, sizeof(lSize));
	if (lSize > 0)
		file.Write(pbuffer, lSize);

ERROR_ENCOUNTERED:
	if (pbuffer)
		delete [] pbuffer;

	return hr;
}
