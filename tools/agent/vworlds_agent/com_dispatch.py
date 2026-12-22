"""Zero-dependency Windows COM IDispatch client using Python stdlib ctypes.

Supports both 64-bit (x64-sdl3) and 32-bit (win32-classic / win32-sdl3) Python
interpreters on Windows without requiring pywin32 or comtypes. Mirrors the late-
bound automation calls used across V-Worlds scripts (CreateObject, dynamic
property get/put/putref, indexed getters, and method invocation), and hears
what a client reports (ClientSite), which pywin32 can't: that isn't a
dispinterface.
"""
from __future__ import annotations

import ctypes
import sys
import traceback
from ctypes import POINTER, Structure, Union, byref, c_double, c_float, c_int16
from ctypes import c_int32, c_int64, c_long, c_uint, c_ulong, c_ushort, c_void_p
from ctypes import c_wchar_p

IS_WINDOWS = sys.platform == "win32"

CLSCTX_INPROC_SERVER = 0x1
CLSCTX_LOCAL_SERVER = 0x4
CLSCTX_ALL = CLSCTX_INPROC_SERVER | CLSCTX_LOCAL_SERVER

DISPATCH_METHOD = 0x1
DISPATCH_PROPERTYGET = 0x2
DISPATCH_PROPERTYPUT = 0x4
DISPATCH_PROPERTYPUTREF = 0x8

DISPID_PROPERTYPUT = -3

LOCALE_USER_DEFAULT = 0x0400

VT_EMPTY = 0
VT_NULL = 1
VT_I2 = 2
VT_I4 = 3
VT_R4 = 4
VT_R8 = 5
VT_BSTR = 8
VT_DISPATCH = 9
VT_ERROR = 10
VT_BOOL = 11
VT_VARIANT = 12
VT_UNKNOWN = 13
VT_I1 = 16
VT_UI1 = 17
VT_UI2 = 18
VT_UI4 = 19
VT_I8 = 20
VT_UI8 = 21
VT_INT = 22
VT_UINT = 23
VT_BYREF = 0x4000

DISP_E_MEMBERNOTFOUND = -2147352573   # 0x80020003
DISP_E_TYPEMISMATCH = -2147352571     # 0x80020005
DISP_E_UNKNOWNNAME = -2147352570      # 0x80020006
DISP_E_EXCEPTION = -2147352567        # 0x80020009
DISP_E_BADPARAMCOUNT = -2147352562    # 0x8002000E
DISP_E_PARAMNOTOPTIONAL = -2147352561 # 0x8002000F
E_NOINTERFACE = -2147467262           # 0x80004002
REGDB_E_CLASSNOTREG = -2147221164     # 0x80040154
RPC_E_CHANGED_MODE = -2147417850      # 0x80010106

_METHOD_FALLBACK_HRS = {
    DISP_E_MEMBERNOTFOUND,
    DISP_E_BADPARAMCOUNT,
    DISP_E_PARAMNOTOPTIONAL,
    DISP_E_TYPEMISMATCH,
}


class ComDispatchError(RuntimeError):
    def __init__(self, message: str, hresult: int | None = None):
        super().__init__(message)
        self.hresult = hresult


class GUID(Structure):
    _fields_ = [
        ("Data1", c_ulong),
        ("Data2", c_ushort),
        ("Data3", c_ushort),
        ("Data4", ctypes.c_ubyte * 8),
    ]


IID_NULL = GUID(0, 0, 0, (ctypes.c_ubyte * 8)(0, 0, 0, 0, 0, 0, 0, 0))
IID_IDispatch = GUID(
    0x00020400, 0x0000, 0x0000,
    (ctypes.c_ubyte * 8)(0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46),
)
IID_IUnknown = GUID(
    0x00000000, 0x0000, 0x0000,
    (ctypes.c_ubyte * 8)(0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46),
)
IID_IConnectionPointContainer = GUID(
    0xB196B284, 0xBAB4, 0x101A,
    (ctypes.c_ubyte * 8)(0xB6, 0x9C, 0x00, 0xAA, 0x00, 0x34, 0x1D, 0x07),
)
IID_IVWClientSite = GUID(             # vwcommon/vwclient.idl
    0x590D9822, 0xA417, 0x11CF,
    (ctypes.c_ubyte * 8)(0x9B, 0xF0, 0x00, 0x80, 0xC7, 0xA5, 0x6A, 0x8A),
)


class _VariantPayload(Union):
    _fields_ = [
        ("iVal", c_int16),
        ("lVal", c_int32),
        ("llVal", c_int64),
        ("fltVal", c_float),
        ("dblVal", c_double),
        ("boolVal", c_int16),
        ("scode", c_int32),
        ("bstrVal", c_void_p),
        ("pdispVal", c_void_p),
        ("punkVal", c_void_p),
        ("pvoid", c_void_p),
        ("_pad", c_void_p * 2),
    ]


class VARIANT(Structure):
    _fields_ = [
        ("vt", c_ushort),
        ("wReserved1", c_ushort),
        ("wReserved2", c_ushort),
        ("wReserved3", c_ushort),
        ("val", _VariantPayload),
    ]


class DISPPARAMS(Structure):
    _fields_ = [
        ("rgvarg", POINTER(VARIANT)),
        ("rgdispidNamedArgs", POINTER(c_long)),
        ("cArgs", c_uint),
        ("cNamedArgs", c_uint),
    ]


class EXCEPINFO(Structure):
    _fields_ = [
        ("wCode", c_ushort),
        ("wReserved", c_ushort),
        ("bstrSource", c_void_p),
        ("bstrDescription", c_void_p),
        ("bstrHelpFile", c_void_p),
        ("dwHelpContext", c_ulong),
        ("pvReserved", c_void_p),
        ("pfnDeferredFillIn", c_void_p),
        ("scode", c_long),
    ]


if IS_WINDOWS:
    _ole32 = ctypes.windll.ole32
    _oleaut32 = ctypes.windll.oleaut32
    _user32 = ctypes.windll.user32

    _ole32.CoInitialize.argtypes = [c_void_p]
    _ole32.CoInitialize.restype = c_long

    _ole32.CLSIDFromProgID.argtypes = [c_wchar_p, POINTER(GUID)]
    _ole32.CLSIDFromProgID.restype = c_long

    _ole32.CoCreateInstance.argtypes = [
        POINTER(GUID), c_void_p, c_ulong, POINTER(GUID), POINTER(c_void_p)
    ]
    _ole32.CoCreateInstance.restype = c_long

    _oleaut32.SysAllocString.argtypes = [c_wchar_p]
    _oleaut32.SysAllocString.restype = c_void_p

    _oleaut32.SysFreeString.argtypes = [c_void_p]
    _oleaut32.SysFreeString.restype = None

    _oleaut32.VariantInit.argtypes = [POINTER(VARIANT)]
    _oleaut32.VariantInit.restype = None

    _oleaut32.VariantClear.argtypes = [POINTER(VARIANT)]
    _oleaut32.VariantClear.restype = c_long

    _WINFUNCTYPE = ctypes.WINFUNCTYPE
    _QI_FN = _WINFUNCTYPE(c_long, c_void_p, POINTER(GUID), POINTER(c_void_p))
    _ADDREF_FN = _WINFUNCTYPE(c_ulong, c_void_p)
    _RELEASE_FN = _WINFUNCTYPE(c_ulong, c_void_p)
    _GETIDS_FN = _WINFUNCTYPE(
        c_long, c_void_p, POINTER(GUID), POINTER(c_wchar_p), c_uint, c_ulong, POINTER(c_long)
    )
    _INVOKE_FN = _WINFUNCTYPE(
        c_long, c_void_p, c_long, POINTER(GUID), c_ulong, c_ushort,
        POINTER(DISPPARAMS), POINTER(VARIANT), POINTER(EXCEPINFO), POINTER(c_uint)
    )

    # IConnectionPointContainer::FindConnectionPoint, IConnectionPoint::Advise and Unadvise
    _FIND_POINT_FN = _WINFUNCTYPE(c_long, c_void_p, POINTER(GUID), POINTER(c_void_p))
    _ADVISE_FN = _WINFUNCTYPE(c_long, c_void_p, c_void_p, POINTER(c_ulong))
    _UNADVISE_FN = _WINFUNCTYPE(c_long, c_void_p, c_ulong)

    class _MSG(Structure):
        _fields_ = [
            ("hwnd", c_void_p),
            ("message", c_uint),
            ("wParam", ctypes.c_size_t),
            ("lParam", ctypes.c_ssize_t),
            ("time", c_ulong),
            ("pt_x", c_long),
            ("pt_y", c_long),
        ]

    _user32.PeekMessageW.argtypes = [POINTER(_MSG), c_void_p, c_uint, c_uint, c_uint]
    _user32.PeekMessageW.restype = c_int32
    _user32.TranslateMessage.argtypes = [POINTER(_MSG)]
    _user32.TranslateMessage.restype = c_int32
    _user32.DispatchMessageW.argtypes = [POINTER(_MSG)]
    _user32.DispatchMessageW.restype = ctypes.c_ssize_t


def _vtable_entry(ptr: int, index: int) -> int:
    vtable = ctypes.cast(c_void_p(ptr), POINTER(c_void_p)).contents.value
    slot = ctypes.cast(c_void_p(vtable + index * ctypes.sizeof(c_void_p)), POINTER(c_void_p))
    return int(slot.contents.value)


def _fmt_hr(hr: int) -> str:
    return f"0x{hr & 0xFFFFFFFF:08X}"


def _bstr_to_str(ptr: int | None) -> str:
    if not ptr:
        return ""
    return ctypes.wstring_at(ptr)


def co_initialize() -> None:
    if not IS_WINDOWS:
        raise ComDispatchError("COM automation is only available on Windows")
    hr = _ole32.CoInitialize(None)
    if hr < 0 and hr != RPC_E_CHANGED_MODE:
        raise ComDispatchError(f"CoInitialize failed ({_fmt_hr(hr)})", hr)


def pump_messages() -> None:
    if not IS_WINDOWS:
        return
    msg = _MSG()
    PM_REMOVE = 0x0001
    while _user32.PeekMessageW(byref(msg), None, 0, 0, PM_REMOVE):
        _user32.TranslateMessage(byref(msg))
        _user32.DispatchMessageW(byref(msg))


def _py_to_variant(val) -> VARIANT:
    var = VARIANT()
    _oleaut32.VariantInit(byref(var))
    if val is None:
        var.vt = VT_EMPTY
    elif isinstance(val, bool):
        var.vt = VT_BOOL
        var.val.boolVal = -1 if val else 0
    elif isinstance(val, int):
        if -2147483648 <= val <= 2147483647:
            var.vt = VT_I4
            var.val.lVal = val
        else:
            var.vt = VT_R8
            var.val.dblVal = float(val)
    elif isinstance(val, float):
        var.vt = VT_R8
        var.val.dblVal = val
    elif isinstance(val, str):
        var.vt = VT_BSTR
        var.val.bstrVal = _oleaut32.SysAllocString(val)
    elif isinstance(val, DispatchObject):
        var.vt = VT_DISPATCH
        var.val.pdispVal = val._ptr
        if val._ptr:
            _ADDREF_FN(_vtable_entry(val._ptr, 1))(val._ptr)
    else:
        var.vt = VT_BSTR
        var.val.bstrVal = _oleaut32.SysAllocString(str(val))
    return var


def _variant_to_py(var: VARIANT):
    vt = var.vt
    if vt & VT_BYREF:
        base = vt & ~VT_BYREF
        ptr = var.val.pvoid
        if not ptr:
            return None
        if base == VT_VARIANT:
            inner = ctypes.cast(c_void_p(ptr), POINTER(VARIANT)).contents
            return _variant_to_py(inner)
        if base == VT_I4:
            return int(ctypes.cast(c_void_p(ptr), POINTER(c_int32)).contents.value)
        if base == VT_R4:
            return float(ctypes.cast(c_void_p(ptr), POINTER(c_float)).contents.value)
        if base == VT_R8:
            return float(ctypes.cast(c_void_p(ptr), POINTER(c_double)).contents.value)
        if base == VT_BOOL:
            return ctypes.cast(c_void_p(ptr), POINTER(c_int16)).contents.value != 0
        if base == VT_BSTR:
            bptr = ctypes.cast(c_void_p(ptr), POINTER(c_void_p)).contents.value
            return _bstr_to_str(bptr)
        if base == VT_DISPATCH:
            dptr = ctypes.cast(c_void_p(ptr), POINTER(c_void_p)).contents.value
            if dptr:
                _ADDREF_FN(_vtable_entry(dptr, 1))(dptr)
                return DispatchObject(dptr)
            return None
        return None
    if vt in (VT_EMPTY, VT_NULL):
        return None
    if vt == VT_BOOL:
        return var.val.boolVal != 0
    if vt in (VT_I2, VT_I1):
        return int(var.val.iVal)
    if vt in (VT_I4, VT_INT, VT_UI1, VT_UI2, VT_UI4, VT_UINT, VT_ERROR):
        return int(var.val.lVal)
    if vt in (VT_I8, VT_UI8):
        return int(var.val.llVal)
    if vt == VT_R4:
        return float(var.val.fltVal)
    if vt == VT_R8:
        return float(var.val.dblVal)
    if vt == VT_BSTR:
        return _bstr_to_str(var.val.bstrVal)
    if vt == VT_DISPATCH:
        ptr = var.val.pdispVal
        if not ptr:
            return None
        _ADDREF_FN(_vtable_entry(ptr, 1))(ptr)
        return DispatchObject(ptr)
    if vt == VT_UNKNOWN:
        punk = var.val.punkVal
        if not punk:
            return None
        pdisp = c_void_p(0)
        hr = _QI_FN(_vtable_entry(punk, 0))(punk, byref(IID_IDispatch), byref(pdisp))
        if hr >= 0 and pdisp.value:
            return DispatchObject(int(pdisp.value))
        return None
    return None


class _BoundMethod:
    def __init__(self, obj: "DispatchObject", dispid: int, name: str):
        self._obj = obj
        self._dispid = dispid
        self._name = name

    def __call__(self, *args):
        return self._obj._invoke(
            self._dispid,
            DISPATCH_METHOD | DISPATCH_PROPERTYGET,
            args,
            member_name=self._name,
        )


class DispatchObject:
    """Late-bound COM IDispatch proxy supporting properties and methods."""

    def __init__(self, ptr: int, own_ref: bool = True):
        object.__setattr__(self, "_ptr", int(ptr))
        object.__setattr__(self, "_dispid_cache", {})
        if not own_ref and ptr:
            _ADDREF_FN(_vtable_entry(ptr, 1))(ptr)

    def __del__(self):
        ptr = getattr(self, "_ptr", 0)
        if ptr and IS_WINDOWS:
            try:
                _RELEASE_FN(_vtable_entry(ptr, 2))(ptr)
            except Exception:
                pass
            try:
                object.__setattr__(self, "_ptr", 0)
            except Exception:
                pass

    def _get_dispid(self, name: str) -> int:
        # Always query GetIDsOfNames fresh: V-Worlds IThing dynamically allocates
        # and re-indexes property DISPIDs when instance properties are added.
        ptr = object.__getattribute__(self, "_ptr")
        if not ptr:
            raise ComDispatchError("COM object has been released")
        cname = c_wchar_p(name)
        dispid = c_long(0)
        hr = _GETIDS_FN(_vtable_entry(ptr, 5))(
            ptr, byref(IID_NULL), byref(cname), 1, LOCALE_USER_DEFAULT, byref(dispid)
        )
        if hr < 0:
            raise ComDispatchError(f"Unknown COM member {name!r} ({_fmt_hr(hr)})", hr)
        return int(dispid.value)

    def _invoke(self, dispid: int, flags: int, args=(), named_dispid: int | None = None,
                member_name: str = ""):
        ptr = object.__getattribute__(self, "_ptr")
        if not ptr:
            raise ComDispatchError("COM object has been released")
        n = len(args)
        variants = (VARIANT * n)() if n else None
        for idx, py_val in enumerate(reversed(args)):
            variants[idx] = _py_to_variant(py_val)
        dp = DISPPARAMS()
        dp.cArgs = n
        dp.rgvarg = variants
        named = c_long(named_dispid) if named_dispid is not None else None
        if named is not None:
            dp.rgdispidNamedArgs = ctypes.pointer(named)
            dp.cNamedArgs = 1
        result = VARIANT()
        _oleaut32.VariantInit(byref(result))
        excep = EXCEPINFO()
        arg_err = c_uint(0)
        try:
            hr = _INVOKE_FN(_vtable_entry(ptr, 6))(
                ptr, dispid, byref(IID_NULL), LOCALE_USER_DEFAULT,
                flags, byref(dp), byref(result), byref(excep), byref(arg_err),
            )
            if hr < 0:
                detail = _bstr_to_str(excep.bstrDescription) or _bstr_to_str(excep.bstrSource)
                msg = f"COM {member_name or dispid} failed ({_fmt_hr(hr)})"
                if detail:
                    msg += f": {detail}"
                raise ComDispatchError(msg, hr)
            return _variant_to_py(result)
        finally:
            _oleaut32.VariantClear(byref(result))
            if variants is not None:
                for i in range(n):
                    _oleaut32.VariantClear(byref(variants[i]))
            for bptr in (excep.bstrSource, excep.bstrDescription, excep.bstrHelpFile):
                if bptr:
                    _oleaut32.SysFreeString(bptr)

    def __getattr__(self, name: str):
        if name.startswith("_"):
            raise AttributeError(name)
        try:
            dispid = self._get_dispid(name)
        except ComDispatchError as exc:
            raise AttributeError(str(exc)) from exc
        # Try zero-arg property get first; if the member is a method or indexed
        # property, COM returns DISP_E_MEMBERNOTFOUND / BADPARAMCOUNT / etc.
        try:
            return self._invoke(dispid, DISPATCH_PROPERTYGET, (), member_name=name)
        except ComDispatchError as exc:
            if exc.hresult in _METHOD_FALLBACK_HRS:
                return _BoundMethod(self, dispid, name)
            raise

    def __setattr__(self, name: str, value):
        if name.startswith("_"):
            object.__setattr__(self, name, value)
            return
        dispid = self._get_dispid(name)
        if isinstance(value, DispatchObject):
            try:
                self._invoke(
                    dispid, DISPATCH_PROPERTYPUTREF, (value,),
                    named_dispid=DISPID_PROPERTYPUT, member_name=name,
                )
                return
            except ComDispatchError:
                pass
        self._invoke(
            dispid, DISPATCH_PROPERTYPUT, (value,),
            named_dispid=DISPID_PROPERTYPUT, member_name=name,
        )

    def _call_method(self, name: str, *args):
        dispid = self._get_dispid(name)
        return self._invoke(dispid, DISPATCH_METHOD | DISPATCH_PROPERTYGET, args, member_name=name)


# A VARIANT that is passed by value: 64-bit callers pass the address of a copy, 32-bit callers push its 16 bytes.
_VARIANT_BY_VALUE = [POINTER(VARIANT)] if ctypes.sizeof(c_void_p) == 8 else [c_ulong] * 4


def _by_value(raw) -> VARIANT:
    return raw[0].contents if len(raw) == 1 else VARIANT.from_buffer_copy((c_ulong * 4)(*raw))


def _borrowed(ptr):
    """The object behind an interface pointer that belongs to the caller (every V-Worlds interface is dual)."""
    return DispatchObject(ptr, own_ref=False) if ptr else None


class ClientSite:
    """Hears what a V-Worlds client reports (IVWClientSite in vwcommon/vwclient.idl).

    handler(event, *arguments) gets each call, with objects as DispatchObject and strings as str. Calls come on the
    client's own thread, while it is being used or messages are pumped.
    """

    # The interface's methods in the order of its vtable, after IUnknown's: name, number of objects, strings, longs,
    # and whether a VARIANT comes last.
    METHODS = (
        ("OnConnect", 1, 0, 0, False),
        ("OnDisconnect", 1, 0, 0, False),
        ("OnUserConnect", 1, 0, 0, False),
        ("OnUserDisconnect", 1, 0, 0, False),
        ("OnUserReconnect", 3, 0, 0, False),
        ("OnTrace", 0, 1, 0, False),
        ("OnReport", 0, 1, 1, False),
        ("OnUIEvent", 1, 1, 0, True),
    )

    def __init__(self, client: DispatchObject, handler):
        self._handler = handler
        self._point = 0
        self._cookie = c_ulong(0)
        self._entries = [
            _WINFUNCTYPE(c_long, c_void_p, POINTER(GUID), POINTER(c_void_p))(self._query),
            _WINFUNCTYPE(c_ulong, c_void_p)(lambda _this: 2),     # Python keeps this object, not COM
            _WINFUNCTYPE(c_ulong, c_void_p)(lambda _this: 1),
        ] + [self._entry(*method) for method in self.METHODS]
        self._vtable = (c_void_p * len(self._entries))(
            *(ctypes.cast(entry, c_void_p).value for entry in self._entries))
        self._this = c_void_p(ctypes.addressof(self._vtable))

        container, point = c_void_p(0), c_void_p(0)
        hr = _QI_FN(_vtable_entry(client._ptr, 0))(
            client._ptr, byref(IID_IConnectionPointContainer), byref(container))
        if hr < 0:
            raise ComDispatchError(f"the client reports no events ({_fmt_hr(hr)})", hr)
        try:
            hr = _FIND_POINT_FN(_vtable_entry(container.value, 4))(
                container.value, byref(IID_IVWClientSite), byref(point))
        finally:
            _RELEASE_FN(_vtable_entry(container.value, 2))(container.value)
        if hr < 0:
            raise ComDispatchError(f"the client has no IVWClientSite events ({_fmt_hr(hr)})", hr)
        self._point = point.value
        hr = _ADVISE_FN(_vtable_entry(self._point, 5))(
            self._point, ctypes.addressof(self._this), byref(self._cookie))
        if hr < 0:
            self.close()
            raise ComDispatchError(f"Advise failed ({_fmt_hr(hr)})", hr)

    def close(self) -> None:
        point, self._point = self._point, 0
        if point:
            if self._cookie.value:
                _UNADVISE_FN(_vtable_entry(point, 6))(point, self._cookie)
            _RELEASE_FN(_vtable_entry(point, 2))(point)

    def _query(self, this, iid, out) -> int:
        ours = bytes(iid.contents) in (bytes(IID_IUnknown), bytes(IID_IVWClientSite))
        out[0] = this if ours else None
        return 0 if ours else E_NOINTERFACE

    def _entry(self, name, objects, strings, longs, variant):
        def call(_this, *raw):
            try:
                args = [_borrowed(p) for p in raw[:objects]]
                args += [_bstr_to_str(p) for p in raw[objects:objects + strings]]
                args += raw[objects + strings:objects + strings + longs]
                if variant:
                    args.append(_variant_to_py(_by_value(raw[objects + strings + longs:])))
                self._handler(name, *args)
            except Exception:
                traceback.print_exc()
            return 0

        types = [c_void_p] * (objects + strings) + [c_long] * longs + (_VARIANT_BY_VALUE if variant else [])
        return _WINFUNCTYPE(c_long, c_void_p, *types)(call)


def dispatch(prog_id: str) -> DispatchObject:
    """Create a late-bound COM object by ProgID via CoCreateInstance."""
    co_initialize()
    clsid = GUID()
    hr = _ole32.CLSIDFromProgID(prog_id, byref(clsid))
    if hr < 0:
        raise ComDispatchError(f"CLSIDFromProgID({prog_id!r}) failed ({_fmt_hr(hr)})", hr)
    pdisp = c_void_p(0)
    hr = _ole32.CoCreateInstance(
        byref(clsid), None, CLSCTX_ALL, byref(IID_IDispatch), byref(pdisp)
    )
    if hr < 0 or not pdisp.value:
        raise ComDispatchError(f"CoCreateInstance({prog_id!r}) failed ({_fmt_hr(hr)})", hr)
    return DispatchObject(int(pdisp.value), own_ref=True)
