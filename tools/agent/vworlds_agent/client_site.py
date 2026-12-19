"""IVWClientSite for the built-in x86 and x64 Windows IDispatch backend."""

import ctypes as c
from sysconfig import get_platform
from uuid import UUID
from weakref import WeakMethod

from . import com_dispatch as com


PTR = c.c_void_p
LONG = c.c_long
SITE = UUID("590D9822-A417-11CF-9BF0-0080C7A56A8A").bytes_le  # vwcommon/vwclient.idl
CONTAINER = UUID("B196B284-BAB4-101A-B69C-00AA00341D07").bytes_le
UNKNOWN = UUID("00000000-0000-0000-C000-000000000046").bytes_le


def invoke(ptr, slot, *args):
    method = c.WINFUNCTYPE(LONG, PTR, *([PTR] * len(args)))
    result = method(com._vtable_entry(ptr, slot))(ptr, *args)
    if result < 0:
        raise RuntimeError(f"Connection point call {slot} failed ({result & 0xffffffff:#x})")


def release(ptr):
    com._RELEASE_FN(com._vtable_entry(ptr, 2))(ptr)


class TellListener:
    """Keep callbacks alive through Unadvise. Forward OnTell and OnReport."""

    # Native code holds the interface pointer independently of Python references.
    # Keep the vtable pinned if a failing Unadvise leaves that pointer in use.
    _live = {}

    def __init__(self, client, receive):
        abi = get_platform(), c.sizeof(PTR), c.sizeof(com.VARIANT)
        if abi not in (("win32", 4, 16), ("win-amd64", 8, 24)):
            raise RuntimeError("The native OnTell sink requires the Windows x86 or x64 ABI")
        self.receive = WeakMethod(receive)
        self.refs = 1
        self.callbacks = []

        def callback(func, *types):
            fn = c.WINFUNCTYPE(LONG, PTR, *types)(func)
            self.callbacks.append(fn)
            return c.cast(fn, PTR).value

        def add_ref(this):
            self.refs += 1
            return self.refs

        def drop_ref(this):
            self.refs -= 1
            return self.refs

        def query(this, iid, output):
            if not iid or not output:
                return -2147467261  # E_POINTER
            if c.string_at(iid, 16) not in (SITE, UNKNOWN):
                output[0] = None
                return -2147467262  # E_NOINTERFACE
            output[0] = this
            add_ref(this)
            return 0

        def ignore(*args):
            return 0

        def report(this, text, category):
            try:
                listener = self.receive() if self.receive else None
                if listener and text:
                    listener(c.wstring_at(text), category)
            except Exception:
                pass
            return 0

        # IVWClientSite::OnUIEvent takes a VARIANT by value. Windows x64 passes
        # an indirect pointer. Win32 stdcall places 16 bytes on the stack.
        # Use four DWORDs on x86 to avoid passing a ctypes union by value.
        indirect = c.sizeof(PTR) == 8
        event_args = (c.POINTER(com.VARIANT),) if indirect else (c.c_uint32,) * 4

        def event(this, thing, name, *args):
            try:
                listener = self.receive() if self.receive else None
                if listener and name and c.wstring_at(name) == "OnTell":
                    value = (args[0].contents if indirect else
                             com.VARIANT.from_buffer_copy((c.c_uint32 * 4)(*args)))
                    listener(com._variant_to_py(value))
            except Exception:
                # Exceptions must not escape a native COM callback.
                pass
            return 0

        self.vtable = (PTR * 11)(
            callback(query, PTR, c.POINTER(PTR)), callback(add_ref), callback(drop_ref),
            *(callback(ignore, PTR) for _ in range(4)),  # Connect and disconnect callbacks
            callback(ignore, PTR, PTR, PTR), callback(ignore, PTR), callback(report, PTR, LONG),
            callback(event, PTR, PTR, *event_args),
        )
        self.sink = PTR(c.addressof(self.vtable))
        self.cookie = c.c_ulong()
        container = PTR()
        point = PTR()
        invoke(client._ptr, 0, CONTAINER, c.byref(container))
        try:
            invoke(container.value, 4, SITE, c.byref(point))  # FindConnectionPoint
        finally:
            release(container.value)
        self.point = point.value
        try:
            invoke(self.point, 5, c.byref(self.sink), c.byref(self.cookie))  # Advise
            self._live[id(self)] = self
        except Exception:
            release(self.point)
            raise

    def close(self):
        if not self.point:
            return
        self.receive = None
        try:
            method = c.WINFUNCTYPE(LONG, PTR, c.c_ulong)
            hr = method(com._vtable_entry(self.point, 6))(self.point, self.cookie.value)
            if hr < 0:
                raise RuntimeError(f"Unadvise failed ({hr & 0xffffffff:#x})")
            self._live.pop(id(self), None)
        finally:
            release(self.point)
            self.point = None
