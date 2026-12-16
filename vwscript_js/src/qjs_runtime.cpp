#include "vwscript_js/qjs_runtime.h"
#include "vwscript_js/vbs_to_js.h"

#include <quickjs.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <unordered_map>
#include <unordered_set>

namespace vwscript {

namespace {

std::string ToLowerAscii(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (unsigned char c : s) out.push_back(static_cast<char>(std::tolower(c)));
    return out;
}

bool EndsWithInsensitive(const std::string& str, const std::string& suffix) {
    if (str.size() < suffix.size()) return false;
    std::string tail = ToLowerAscii(str.substr(str.size() - suffix.size()));
    return tail == ToLowerAscii(suffix);
}

bool ReadWholeFile(const std::string& path, std::string* out) {
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs) return false;
    std::ostringstream oss;
    oss << ifs.rdbuf();
    *out = oss.str();
    return true;
}

// ============================================================================
// VBScript Runtime Prelude installed into every QuickJS-ng context
// ============================================================================
const char* kVbsPreludePart1 = R"VBSJS(
globalThis.__vbs_exports = Object.create(null);

globalThis.__vbs_bool = function(v) {
    if (v === null || v === undefined) return false;
    if (typeof v === 'boolean') return v;
    if (typeof v === 'number') return v !== 0 && !Number.isNaN(v);
    if (typeof v === 'string') {
        const l = v.toLowerCase();
        if (l === 'true') return true;
        if (l === 'false' || l === '' || l === '0') return false;
        const n = Number(v);
        if (!Number.isNaN(n)) return n !== 0;
        return true;
    }
    return Boolean(v);
};

globalThis.__vbs_not = function(v) {
    if (typeof v === 'boolean') return !v;
    if (typeof v === 'number') return ~(v | 0);
    return !__vbs_bool(v);
};

globalThis.__vbs_and = function(a, b) {
    if (typeof a === 'number' && typeof b === 'number') return (a | 0) & (b | 0);
    return __vbs_bool(a) && __vbs_bool(b);
};

globalThis.__vbs_or = function(a, b) {
    if (typeof a === 'number' && typeof b === 'number') return (a | 0) | (b | 0);
    return __vbs_bool(a) || __vbs_bool(b);
};

globalThis.__vbs_xor = function(a, b) {
    if (typeof a === 'number' && typeof b === 'number') return (a | 0) ^ (b | 0);
    return __vbs_bool(a) !== __vbs_bool(b);
};

globalThis.__vbs_eq = function(a, b) {
    if (a === b) return true;
    if ((a === undefined && b === '') || (a === '' && b === undefined)) return true;
    if ((a === undefined && b === 0) || (a === 0 && b === undefined)) return true;
    if ((a === undefined && b === false) || (a === false && b === undefined)) return true;
    if (a === null || b === null) return false;
    if (typeof a === 'boolean' || typeof b === 'boolean') {
        return __vbs_bool(a) === __vbs_bool(b);
    }
    if (typeof a === 'number' && typeof b === 'string') {
        const nb = Number(b);
        return !Number.isNaN(nb) && a === nb;
    }
    if (typeof a === 'string' && typeof b === 'number') {
        const na = Number(a);
        return !Number.isNaN(na) && na === b;
    }
    return a == b;
};

globalThis.__vbs_cmp = function(a, b) {
    if (a === undefined) a = (typeof b === 'string') ? '' : 0;
    if (b === undefined) b = (typeof a === 'string') ? '' : 0;
    if (typeof a === 'string' && typeof b === 'string') {
        return a < b ? -1 : (a > b ? 1 : 0);
    }
    const na = Number(a);
    const nb = Number(b);
    if (!Number.isNaN(na) && !Number.isNaN(nb)) {
        return na < nb ? -1 : (na > nb ? 1 : 0);
    }
    const sa = String(a);
    const sb = String(b);
    return sa < sb ? -1 : (sa > sb ? 1 : 0);
};

globalThis.__vbs_is = function(a, b) {
    if (typeof globalThis.__vbs_com_is === 'function') {
        return globalThis.__vbs_com_is(a, b);
    }
    if ((a === null || a === undefined) && (b === null || b === undefined)) return true;
    return a === b;
};

globalThis.__vbs_cat = function(a, b) {
    const sa = (a === null || a === undefined) ? '' : String(a);
    const sb = (b === null || b === undefined) ? '' : String(b);
    return sa + sb;
};

globalThis.__vbs_add = function(a, b) {
    if (a === undefined) a = (typeof b === 'string') ? '' : 0;
    if (b === undefined) b = (typeof a === 'string') ? '' : 0;
    if (typeof a === 'string' || typeof b === 'string') {
        return String(a) + String(b);
    }
    return Number(a) + Number(b);
};

globalThis.__vbs_dim = function(...bounds) {
    if (bounds.length === 0) return [];
    const build = (idx) => {
        const n = Math.max(0, Math.trunc(Number(bounds[idx])) + 1);
        const arr = new Array(n);
        if (idx + 1 < bounds.length) {
            for (let i = 0; i < n; ++i) arr[i] = build(idx + 1);
        } else {
            arr.fill(undefined);
        }
        return arr;
    };
    return build(0);
};

globalThis.__vbs_redim = function(existing, preserve, ...bounds) {
    const fresh = __vbs_dim(...bounds);
    if (preserve && Array.isArray(existing) && bounds.length === 1) {
        const copyLen = Math.min(existing.length, fresh.length);
        for (let i = 0; i < copyLen; ++i) fresh[i] = existing[i];
    }
    return fresh;
};

globalThis.__vbs_find_key_ci = function(obj, prop) {
    if (obj === null || obj === undefined) return prop;
    if (prop in obj) return prop;
    const low = String(prop).toLowerCase();
    for (let cur = obj; cur && cur !== Object.prototype; cur = Object.getPrototypeOf(cur)) {
        const keys = Object.getOwnPropertyNames(cur);
        for (let i = 0; i < keys.length; ++i) {
            if (keys[i].toLowerCase() === low) return keys[i];
        }
    }
    return prop;
};

globalThis.__vbs_get = function(obj, prop) {
    if (obj === null || obj === undefined) {
        throw new TypeError("Cannot read property '" + prop + "' of Nothing/Empty");
    }
    if (obj.__vw_com_raw && typeof globalThis.__vbs_com_get === 'function') {
        return globalThis.__vbs_com_get(obj.__vw_com_raw, prop);
    }
    const k = __vbs_find_key_ci(obj, prop);
    return obj[k];
};

globalThis.__vbs_set = function(obj, prop, val) {
    if (obj === null || obj === undefined) {
        throw new TypeError("Cannot set property '" + prop + "' of Nothing/Empty");
    }
    if (obj.__vw_com_raw && typeof globalThis.__vbs_com_put === 'function') {
        globalThis.__vbs_com_put(obj.__vw_com_raw, prop, val);
        return;
    }
    const k = __vbs_find_key_ci(obj, prop);
    obj[k] = val;
};

globalThis.__vbs_call = function(target, ...args) {
    if (Array.isArray(target)) {
        let cur = target;
        for (let i = 0; i < args.length; ++i) cur = cur[Math.trunc(Number(args[i]))];
        return cur;
    }
    if (typeof target === 'function') {
        return target(...args);
    }
    if (target && target.__vw_com_raw && typeof globalThis.__vbs_com_invoke === 'function') {
        return globalThis.__vbs_com_invoke(target.__vw_com_raw, '', args);
    }
    if (target && typeof target === 'object') {
        if (typeof target.Item === 'function') return target.Item(...args);
        if (typeof target.item === 'function') return target.item(...args);
        if (args.length === 1) return target[args[0]];
    }
    throw new TypeError('Target is not callable or indexable');
};

globalThis.__vbs_mcall = function(obj, prop, ...args) {
    if (obj === null || obj === undefined) {
        throw new TypeError("Cannot invoke '" + prop + "' on Nothing/Empty");
    }
    if (obj.__vw_com_raw && typeof globalThis.__vbs_com_invoke === 'function') {
        return globalThis.__vbs_com_invoke(obj.__vw_com_raw, prop, args);
    }
    const k = __vbs_find_key_ci(obj, prop);
    const member = obj[k];
    if (typeof member === 'function') {
        return member.apply(obj, args);
    }
    if (Array.isArray(member)) {
        let cur = member;
        for (let i = 0; i < args.length; ++i) cur = cur[Math.trunc(Number(args[i]))];
        return cur;
    }
    if (args.length === 0) return member;
    if (member && typeof member === 'object') {
        if (typeof member.Item === 'function') return member.Item(...args);
        if (args.length === 1) return member[args[0]];
    }
    throw new TypeError("Member '" + prop + "' is not callable");
};

globalThis.__vbs_set_elem = function(arr, indices, val) {
    if (Array.isArray(arr)) {
        let cur = arr;
        for (let i = 0; i + 1 < indices.length; ++i) {
            const idx = Math.trunc(Number(indices[i]));
            if (!Array.isArray(cur[idx])) cur[idx] = [];
            cur = cur[idx];
        }
        cur[Math.trunc(Number(indices[indices.length - 1]))] = val;
        return;
    }
    if (arr && typeof arr === 'object' && indices.length === 1) {
        arr[indices[0]] = val;
        return;
    }
    throw new TypeError('Indexed assignment target is not an array');
};

globalThis.__vbs_set_indexed = function(obj, prop, indices, val) {
    if (obj === null || obj === undefined) {
        throw new TypeError("Cannot assign indexed property '" + prop + "' on Nothing/Empty");
    }
    if (obj.__vw_com_raw && typeof globalThis.__vbs_com_put_indexed === 'function') {
        globalThis.__vbs_com_put_indexed(obj.__vw_com_raw, prop, indices, val);
        return;
    }
    const k = __vbs_find_key_ci(obj, prop);
    const setter = obj['set_' + k] || obj['Set' + prop];
    if (typeof setter === 'function') {
        setter.apply(obj, [...indices, val]);
        return;
    }
    const cur = obj[k];
    if (Array.isArray(cur)) {
        __vbs_set_elem(cur, indices, val);
        return;
    }
    if (cur && typeof cur === 'object' && indices.length === 1) {
        cur[indices[0]] = val;
        return;
    }
    if (typeof obj.__setIndexed === 'function') {
        obj.__setIndexed(prop, indices, val);
        return;
    }
    if (!obj[k]) obj[k] = {};
    obj[k][indices[0]] = val;
};

globalThis.__vbs_iter = function(coll) {
    if (coll === null || coll === undefined) return [];
    if (Array.isArray(coll)) return coll;
    if (coll.__vw_com_raw && typeof globalThis.__vbs_com_enum === 'function') {
        return globalThis.__vbs_com_enum(coll.__vw_com_raw);
    }
    if (typeof coll[Symbol.iterator] === 'function') {
        return Array.from(coll);
    }
    const countKey = __vbs_find_key_ci(coll, 'Count');
    if (typeof coll[countKey] === 'number') {
        const n = coll[countKey];
        const out = [];
        const propFn = coll[__vbs_find_key_ci(coll, 'Property')];
        const itemFn = coll[__vbs_find_key_ci(coll, 'Item')];
        const thingFn = coll[__vbs_find_key_ci(coll, 'Thing')];
        for (let i = 0; i < n; ++i) {
            if (typeof propFn === 'function') out.push(propFn.call(coll, i));
            else if (typeof itemFn === 'function') out.push(itemFn.call(coll, i));
            else if (typeof thingFn === 'function') out.push(thingFn.call(coll, i));
            else out.push(coll[i]);
        }
        return out;
    }
    return Object.values(coll);
};
)VBSJS";

const char* kVbsPreludePart2 = R"VBSJS(
// ---- VBScript Built-In Functions ----
globalThis.__vbs_fn_len = (s) => (s === null || s === undefined) ? 0 : String(s).length;
globalThis.__vbs_fn_left = (s, n) => String(s ?? '').slice(0, Math.max(0, Math.trunc(Number(n))));
globalThis.__vbs_fn_right = (s, n) => {
    const str = String(s ?? '');
    const k = Math.max(0, Math.trunc(Number(n)));
    return k === 0 ? '' : str.slice(Math.max(0, str.length - k));
};
globalThis.__vbs_fn_mid = (s, start, len) => {
    const str = String(s ?? '');
    const st = Math.max(0, Math.trunc(Number(start)) - 1);
    if (len === undefined) return str.slice(st);
    return str.slice(st, st + Math.max(0, Math.trunc(Number(len))));
};
globalThis.__vbs_fn_instr = (...args) => {
    let start = 1, s1 = '', s2 = '', cmp = 0;
    if (args.length === 2) {
        s1 = String(args[0] ?? '');
        s2 = String(args[1] ?? '');
    } else if (args.length >= 3) {
        start = Math.max(1, Math.trunc(Number(args[0])));
        s1 = String(args[1] ?? '');
        s2 = String(args[2] ?? '');
        if (args.length >= 4) cmp = Math.trunc(Number(args[3]));
    }
    if (s2.length === 0) return start <= s1.length + 1 ? start : 0;
    const hay = cmp === 1 ? s1.toLowerCase() : s1;
    const ndl = cmp === 1 ? s2.toLowerCase() : s2;
    const idx = hay.indexOf(ndl, start - 1);
    return idx < 0 ? 0 : idx + 1;
};
globalThis.__vbs_fn_instrrev = (s1, s2, start = -1, cmp = 0) => {
    const str1 = String(s1 ?? '');
    const str2 = String(s2 ?? '');
    const hay = cmp === 1 ? str1.toLowerCase() : str1;
    const ndl = cmp === 1 ? str2.toLowerCase() : str2;
    const from = (start === undefined || start < 0) ? str1.length : Math.trunc(Number(start)) - 1;
    const idx = hay.lastIndexOf(ndl, from);
    return idx < 0 ? 0 : idx + 1;
};
globalThis.__vbs_fn_ucase = (s) => String(s ?? '').toUpperCase();
globalThis.__vbs_fn_lcase = (s) => String(s ?? '').toLowerCase();
globalThis.__vbs_fn_trim = (s) => String(s ?? '').trim();
globalThis.__vbs_fn_ltrim = (s) => String(s ?? '').replace(/^\s+/, '');
globalThis.__vbs_fn_rtrim = (s) => String(s ?? '').replace(/\s+$/, '');
globalThis.__vbs_fn_space = (n) => ' '.repeat(Math.max(0, Math.trunc(Number(n))));
globalThis.__vbs_fn_string = (n, ch) => {
    const c = typeof ch === 'number' ? String.fromCharCode(ch & 0xFF) : String(ch ?? '').charAt(0);
    return c.repeat(Math.max(0, Math.trunc(Number(n))));
};
globalThis.__vbs_fn_strreverse = (s) => String(s ?? '').split('').reverse().join('');
globalThis.__vbs_fn_strcomp = (a, b, cmp = 0) => {
    let sa = String(a ?? ''), sb = String(b ?? '');
    if (cmp === 1) { sa = sa.toLowerCase(); sb = sb.toLowerCase(); }
    return sa < sb ? -1 : (sa > sb ? 1 : 0);
};
globalThis.__vbs_fn_replace = (expr, find, repl, start = 1, count = -1, cmp = 0) => {
    let s = String(expr ?? '');
    const f = String(find ?? '');
    const r = String(repl ?? '');
    const st = Math.max(0, Math.trunc(Number(start ?? 1)) - 1);
    s = s.slice(st);
    if (f.length === 0) return s;
    const maxCount = (count === undefined || count < 0) ? Infinity : Math.trunc(Number(count));
    let out = '';
    let pos = 0;
    let replaced = 0;
    const hay = cmp === 1 ? s.toLowerCase() : s;
    const ndl = cmp === 1 ? f.toLowerCase() : f;
    while (replaced < maxCount) {
        const idx = hay.indexOf(ndl, pos);
        if (idx < 0) break;
        out += s.slice(pos, idx) + r;
        pos = idx + f.length;
        ++replaced;
    }
    return out + s.slice(pos);
};
globalThis.__vbs_fn_split = (expr, delim = ' ', count = -1) => {
    const s = String(expr ?? '');
    if (s.length === 0) return [];
    const d = delim === undefined ? ' ' : String(delim);
    if (d.length === 0) return [s];
    const parts = s.split(d);
    if (count !== undefined && count >= 0 && parts.length > count) {
        const head = parts.slice(0, count - 1);
        head.push(parts.slice(count - 1).join(d));
        return head;
    }
    return parts;
};
globalThis.__vbs_fn_join = (list, delim = ' ') => {
    if (!Array.isArray(list)) return String(list ?? '');
    return list.map(v => v === null || v === undefined ? '' : String(v)).join(delim === undefined ? ' ' : String(delim));
};
globalThis.__vbs_fn_chr = (n) => String.fromCharCode(Math.trunc(Number(n)) & 0xFF);
globalThis.__vbs_fn_chrw = (n) => String.fromCharCode(Math.trunc(Number(n)) & 0xFFFF);
globalThis.__vbs_fn_asc = (s) => {
    const str = String(s ?? '');
    return str.length === 0 ? 0 : str.charCodeAt(0) & 0xFF;
};
globalThis.__vbs_fn_ascw = (s) => {
    const str = String(s ?? '');
    return str.length === 0 ? 0 : str.charCodeAt(0);
};
globalThis.__vbs_fn_hex = (n) => (Math.trunc(Number(n)) >>> 0).toString(16).toUpperCase();
globalThis.__vbs_fn_oct = (n) => (Math.trunc(Number(n)) >>> 0).toString(8);

globalThis.__vbs_fn_cstr = (v) => {
    if (v === undefined || v === null) return '';
    if (typeof v === 'boolean') return v ? 'True' : 'False';
    return String(v);
};
globalThis.__vbs_fn_cint = (v) => {
    if (typeof v === 'boolean') return v ? -1 : 0;
    return Math.round(Number(v ?? 0)) | 0;
};
globalThis.__vbs_fn_clng = (v) => __vbs_fn_cint(v);
globalThis.__vbs_fn_cbyte = (v) => Math.max(0, Math.min(255, __vbs_fn_cint(v)));
globalThis.__vbs_fn_cdbl = (v) => (typeof v === 'boolean') ? (v ? -1.0 : 0.0) : Number(v ?? 0);
globalThis.__vbs_fn_csng = (v) => Math.fround(__vbs_fn_cdbl(v));
globalThis.__vbs_fn_cbool = (v) => __vbs_bool(v);
globalThis.__vbs_fn_cdate = (v) => (v instanceof Date) ? v : new Date(v);

globalThis.__vbs_fn_isempty = (v) => v === undefined;
globalThis.__vbs_fn_isnull = (v) => v === null;
globalThis.__vbs_fn_isobject = (v) => v !== null && typeof v === 'object' && !Array.isArray(v);
globalThis.__vbs_fn_isarray = (v) => Array.isArray(v);
globalThis.__vbs_fn_isdate = (v) => (v instanceof Date) && !Number.isNaN(v.getTime());
globalThis.__vbs_fn_isnumeric = (v) => {
    if (typeof v === 'number') return !Number.isNaN(v);
    if (typeof v === 'boolean') return true;
    if (typeof v === 'string') {
        const t = v.trim();
        return t.length > 0 && !Number.isNaN(Number(t));
    }
    return false;
};
globalThis.__vbs_fn_typename = (v) => {
    if (v === undefined) return 'Empty';
    if (v === null) return 'Nothing';
    if (typeof v === 'boolean') return 'Boolean';
    if (typeof v === 'string') return 'String';
    if (typeof v === 'number') return Number.isInteger(v) ? 'Long' : 'Double';
    if (Array.isArray(v)) return 'Variant()';
    if (v instanceof Date) return 'Date';
    return 'Object';
};
globalThis.__vbs_fn_vartype = (v) => {
    if (v === undefined) return 0;
    if (v === null) return 1;
    if (typeof v === 'boolean') return 11;
    if (typeof v === 'string') return 8;
    if (typeof v === 'number') return Number.isInteger(v) ? 3 : 5;
    if (Array.isArray(v)) return 8204;
    if (v instanceof Date) return 7;
    return 9;
};

globalThis.__vbs_fn_array = (...items) => items;
globalThis.__vbs_fn_lbound = (arr, dim = 1) => 0;
globalThis.__vbs_fn_ubound = (arr, dim = 1) => {
    let cur = arr;
    for (let d = 1; d < dim && Array.isArray(cur) && cur.length > 0; ++d) cur = cur[0];
    return Array.isArray(cur) ? cur.length - 1 : -1;
};

globalThis.__vbs_fn_int = (v) => Math.floor(Number(v ?? 0));
globalThis.__vbs_fn_fix = (v) => Math.trunc(Number(v ?? 0));
globalThis.__vbs_fn_abs = (v) => Math.abs(Number(v ?? 0));
globalThis.__vbs_fn_sqr = (v) => Math.sqrt(Number(v ?? 0));
globalThis.__vbs_fn_sin = (v) => Math.sin(Number(v ?? 0));
globalThis.__vbs_fn_cos = (v) => Math.cos(Number(v ?? 0));
globalThis.__vbs_fn_tan = (v) => Math.tan(Number(v ?? 0));
globalThis.__vbs_fn_atn = (v) => Math.atan(Number(v ?? 0));
globalThis.__vbs_fn_exp = (v) => Math.exp(Number(v ?? 0));
globalThis.__vbs_fn_log = (v) => Math.log(Number(v ?? 0));
globalThis.__vbs_fn_sgn = (v) => Math.sign(Number(v ?? 0));
globalThis.__vbs_fn_round = (v, digits = 0) => {
    const f = Math.pow(10, Math.trunc(Number(digits ?? 0)));
    return Math.round(Number(v ?? 0) * f) / f;
};

let __vbs_rng_state = 327680;
globalThis.__vbs_fn_randomize = (seed) => {
    const s = (seed === undefined) ? Date.now() : Number(seed);
    __vbs_rng_state = (Math.abs(Math.trunc(s)) & 0xFFFFFF) || 1;
};
globalThis.__vbs_fn_rnd = (n = 1) => {
    if (n !== undefined && Number(n) === 0) return __vbs_rng_state / 16777216.0;
    if (n !== undefined && Number(n) < 0) {
        __vbs_rng_state = (Math.abs(Math.trunc(Number(n) * 1000)) & 0xFFFFFF) || 1;
    }
    __vbs_rng_state = (__vbs_rng_state * 1140671485 + 12820163) & 0xFFFFFF;
    return __vbs_rng_state / 16777216.0;
};

globalThis.__vbs_fn_now = () => new Date();
globalThis.__vbs_fn_date = () => {
    const d = new Date();
    return new Date(d.getFullYear(), d.getMonth(), d.getDate());
};
globalThis.__vbs_fn_time = () => new Date().toTimeString().slice(0, 8);
globalThis.__vbs_fn_timer = () => {
    const d = new Date();
    return d.getHours() * 3600 + d.getMinutes() * 60 + d.getSeconds() + d.getMilliseconds() / 1000.0;
};
globalThis.__vbs_fn_year = (d) => new Date(d).getFullYear();
globalThis.__vbs_fn_month = (d) => new Date(d).getMonth() + 1;
globalThis.__vbs_fn_day = (d) => new Date(d).getDate();
globalThis.__vbs_fn_hour = (d) => new Date(d).getHours();
globalThis.__vbs_fn_minute = (d) => new Date(d).getMinutes();
globalThis.__vbs_fn_second = (d) => new Date(d).getSeconds();
globalThis.__vbs_fn_rgb = (r, g, b) => ((r & 0xFF) | ((g & 0xFF) << 8) | ((b & 0xFF) << 16));
globalThis.__vbs_fn_msgbox = () => 1;
globalThis.__vbs_fn_inputbox = (prompt, title, def = '') => String(def ?? '');
globalThis.__vbs_fn_createobject = () => {
    throw new Error('CreateObject is not enabled in QuickJS sandbox');
};

globalThis.__vbs_wrap_com = function(raw) {
    if (!raw) return null;
    return new Proxy(raw, {
        get(target, prop) {
            if (prop === '__vw_com_raw') return target;
            if (prop === Symbol.iterator) {
                return function() {
                    const arr = globalThis.__vbs_com_enum(target);
                    return arr[Symbol.iterator]();
                };
            }
            if (prop === Symbol.toPrimitive) {
                return () => '[COM Object]';
            }
            if (typeof prop === 'symbol') return undefined;
            return globalThis.__vbs_com_get(target, String(prop));
        },
        set(target, prop, value) {
            if (typeof prop === 'symbol') return false;
            globalThis.__vbs_com_put(target, String(prop), value);
            return true;
        }
    });
};

// V-Worlds ActiveScript executes script modules in the "World" namespace, so
// unqualified `this` and `super` in VBScript resolve to World.This / World.Super.
// Because `this` and `super` are JS reserved keywords, vbs_to_js mangles them
// to `_vbs_this` and `_vbs_super`; expose dynamic getters backed by World.
let __vbs_this_override = undefined;
let __vbs_super_override = undefined;
Object.defineProperty(globalThis, '_vbs_this', {
    configurable: true,
    get() {
        if (__vbs_this_override !== undefined) return __vbs_this_override;
        const w = globalThis.World || globalThis.world;
        return w ? w.This : undefined;
    },
    set(v) { __vbs_this_override = v; }
});
Object.defineProperty(globalThis, '_vbs_super', {
    configurable: true,
    get() {
        if (__vbs_super_override !== undefined) return __vbs_super_override;
        const w = globalThis.World || globalThis.world;
        return w ? w.Super : undefined;
    },
    set(v) { __vbs_super_override = v; }
});
)VBSJS";

#ifdef _WIN32

std::wstring Utf8ToWide(const std::string& s) {
    if (s.empty()) return std::wstring();
    int len = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (len <= 0) return std::wstring();
    std::wstring w(static_cast<size_t>(len), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), len);
    return w;
}

std::string WideToUtf8(const wchar_t* ws, int wlen = -1) {
    if (!ws) return std::string();
    if (wlen < 0) wlen = static_cast<int>(wcslen(ws));
    if (wlen == 0) return std::string();
    int len = WideCharToMultiByte(CP_UTF8, 0, ws, wlen, nullptr, 0, nullptr, nullptr);
    if (len <= 0) return std::string();
    std::string out(static_cast<size_t>(len), '\0');
    WideCharToMultiByte(CP_UTF8, 0, ws, wlen, out.data(), len, nullptr, nullptr);
    return out;
}

#endif  // _WIN32

}  // namespace

struct QjsRuntime::Impl {
    JSRuntime* rt = nullptr;
    JSContext* ctx = nullptr;
    int default_timeout_ms = 2000;

    bool watchdog_armed = false;
    bool watchdog_tripped = false;
    std::chrono::steady_clock::time_point watchdog_deadline;

    RuntimeError last_error;
    std::vector<HostCallback> host_callbacks;

#ifdef _WIN32
    std::vector<std::string> dispid_names;  // DISPID = index + 1
    std::unordered_map<std::string, DISPID> name_to_dispid;
#endif

    struct WatchdogGuard {
        Impl* self;
        bool prev_armed;
        std::chrono::steady_clock::time_point prev_deadline;

        WatchdogGuard(Impl* s, int timeout_ms)
            : self(s), prev_armed(s->watchdog_armed), prev_deadline(s->watchdog_deadline) {
            int ms = (timeout_ms < 0) ? s->default_timeout_ms : timeout_ms;
            s->watchdog_tripped = false;
            if (ms > 0) {
                auto dl = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
                if (!prev_armed || dl < prev_deadline) {
                    s->watchdog_deadline = dl;
                    s->watchdog_armed = true;
                }
            }
        }
        ~WatchdogGuard() {
            self->watchdog_armed = prev_armed;
            self->watchdog_deadline = prev_deadline;
        }
    };

    static int InterruptHandler(JSContext* /*ctx*/, void* opaque) {
        auto* self = static_cast<Impl*>(opaque);
        if (!self || !self->watchdog_armed) return 0;
        if (std::chrono::steady_clock::now() >= self->watchdog_deadline) {
            self->watchdog_tripped = true;
            return 1;
        }
        return 0;
    }

    void CaptureException() {
        last_error = RuntimeError{};
        last_error.has_error = true;
        last_error.timed_out = watchdog_tripped;
        if (watchdog_tripped) {
            last_error.message = "Script execution timed out";
            JSValue exc = JS_GetException(ctx);
            JS_FreeValue(ctx, exc);
            return;
        }
        JSValue exc = JS_GetException(ctx);
        const char* str = JS_ToCString(ctx, exc);
        if (str) {
            last_error.message = str;
            JS_FreeCString(ctx, str);
        } else {
            last_error.message = "Unknown JavaScript exception";
        }
        if (JS_IsObject(exc)) {
            JSValue st = JS_GetPropertyStr(ctx, exc, "stack");
            if (!JS_IsUndefined(st) && !JS_IsException(st)) {
                const char* sst = JS_ToCString(ctx, st);
                if (sst) {
                    last_error.stack = sst;
                    JS_FreeCString(ctx, sst);
                }
            }
            JS_FreeValue(ctx, st);
            JSValue ln = JS_GetPropertyStr(ctx, exc, "lineNumber");
            int32_t line_no = 0;
            if (JS_ToInt32(ctx, &line_no, ln) == 0) {
                last_error.line = line_no;
            }
            JS_FreeValue(ctx, ln);
        }
        JS_FreeValue(ctx, exc);
    }

    JSValue LookupProcedure(const std::string& name) const {
        std::string low = ToLowerAscii(name);
        JSValue global = JS_GetGlobalObject(ctx);

        // 1. Check __vbs_exports[lower]
        JSValue exports_obj = JS_GetPropertyStr(ctx, global, "__vbs_exports");
        if (JS_IsObject(exports_obj)) {
            JSValue fn = JS_GetPropertyStr(ctx, exports_obj, low.c_str());
            if (JS_IsFunction(ctx, fn)) {
                JS_FreeValue(ctx, exports_obj);
                JS_FreeValue(ctx, global);
                return fn;
            }
            JS_FreeValue(ctx, fn);
        }
        JS_FreeValue(ctx, exports_obj);

        // 2. Check exact global name
        JSValue fn = JS_GetPropertyStr(ctx, global, name.c_str());
        if (JS_IsFunction(ctx, fn)) {
            JS_FreeValue(ctx, global);
            return fn;
        }
        JS_FreeValue(ctx, fn);

        // 3. Check mangled/lowercased global name
        std::string mangled = MangleVbsIdentifier(low);
        fn = JS_GetPropertyStr(ctx, global, mangled.c_str());
        if (JS_IsFunction(ctx, fn)) {
            JS_FreeValue(ctx, global);
            return fn;
        }
        JS_FreeValue(ctx, fn);
        JS_FreeValue(ctx, global);
        return JS_UNDEFINED;
    }

    static JSValue HostCallbackTrampoline(JSContext* ctx, JSValueConst /*this_val*/,
                                          int argc, JSValueConst* argv, int magic) {
        auto* self = static_cast<Impl*>(JS_GetContextOpaque(ctx));
        if (!self || magic < 0 || static_cast<size_t>(magic) >= self->host_callbacks.size()) {
            return JS_UNDEFINED;
        }
        std::vector<std::string> args;
        args.reserve(static_cast<size_t>(argc));
        for (int i = 0; i < argc; ++i) {
            const char* s = JS_ToCString(ctx, argv[i]);
            args.emplace_back(s ? s : "");
            if (s) JS_FreeCString(ctx, s);
        }
        std::string res = self->host_callbacks[static_cast<size_t>(magic)](args);
        return JS_NewStringLen(ctx, res.data(), res.size());
    }

#ifdef _WIN32
    static JSClassID& GlobalComClassId() {
        static JSClassID id = 0;
        return id;
    }

    static void ComFinalizer(JSRuntime* /*rt*/, JSValueConst val) {
        auto* pdisp = static_cast<IDispatch*>(JS_GetOpaque(val, GlobalComClassId()));
        if (pdisp) {
            pdisp->Release();
        }
    }

    IDispatch* ExtractComDispatch(JSValueConst val) const {
        if (!JS_IsObject(val)) return nullptr;
        auto* direct = static_cast<IDispatch*>(JS_GetOpaque(val, GlobalComClassId()));
        if (direct) return direct;
        JSValue raw = JS_GetPropertyStr(ctx, val, "__vw_com_raw");
        IDispatch* p = nullptr;
        if (JS_IsObject(raw)) {
            p = static_cast<IDispatch*>(JS_GetOpaque(raw, GlobalComClassId()));
        }
        JS_FreeValue(ctx, raw);
        return p;
    }

    JSValue WrapComDispatch(IDispatch* pdisp) {
        if (!pdisp) return JS_NULL;
        JSValue raw = JS_NewObjectClass(ctx, GlobalComClassId());
        if (JS_IsException(raw)) return raw;
        pdisp->AddRef();
        JS_SetOpaque(raw, pdisp);

        JSValue global = JS_GetGlobalObject(ctx);
        JSValue wrap_fn = JS_GetPropertyStr(ctx, global, "__vbs_wrap_com");
        JSValue proxy = JS_Call(ctx, wrap_fn, JS_UNDEFINED, 1, &raw);
        JS_FreeValue(ctx, wrap_fn);
        JS_FreeValue(ctx, global);
        JS_FreeValue(ctx, raw);
        return proxy;
    }

    JSValue VariantToJs(const VARIANT& var) {
        VARTYPE vt = var.vt;
        if (vt & VT_BYREF) {
            VARTYPE base = vt & ~VT_BYREF;
            VARIANT deref;
            VariantInit(&deref);
            switch (base) {
                case VT_VARIANT:
                    return var.pvarVal ? VariantToJs(*var.pvarVal) : JS_UNDEFINED;
                case VT_I4:
                    return var.plVal ? JS_NewInt32(ctx, *var.plVal) : JS_UNDEFINED;
                case VT_I2:
                    return var.piVal ? JS_NewInt32(ctx, *var.piVal) : JS_UNDEFINED;
                case VT_R4:
                    return var.pfltVal ? JS_NewFloat64(ctx, *var.pfltVal) : JS_UNDEFINED;
                case VT_R8:
                    return var.pdblVal ? JS_NewFloat64(ctx, *var.pdblVal) : JS_UNDEFINED;
                case VT_BOOL:
                    return var.pboolVal ? JS_NewBool(ctx, *var.pboolVal != VARIANT_FALSE) : JS_UNDEFINED;
                case VT_BSTR:
                    if (var.pbstrVal && *var.pbstrVal) {
                        std::string u8 = WideToUtf8(*var.pbstrVal, static_cast<int>(SysStringLen(*var.pbstrVal)));
                        return JS_NewStringLen(ctx, u8.data(), u8.size());
                    }
                    return JS_NewString(ctx, "");
                case VT_DISPATCH:
                    return (var.ppdispVal && *var.ppdispVal) ? WrapComDispatch(*var.ppdispVal) : JS_NULL;
                default:
                    break;
            }
        }

        if (vt & VT_ARRAY) {
            SAFEARRAY* psa = (vt & VT_BYREF) ? (var.pparray ? *var.pparray : nullptr) : var.parray;
            if (!psa) return JS_NewArray(ctx);
            LONG lbound = 0, ubound = -1;
            if (FAILED(SafeArrayGetLBound(psa, 1, &lbound)) ||
                FAILED(SafeArrayGetUBound(psa, 1, &ubound))) {
                return JS_NewArray(ctx);
            }
            JSValue arr = JS_NewArray(ctx);
            VARTYPE elem_vt = vt & ~(VT_ARRAY | VT_BYREF);
            for (LONG idx = lbound; idx <= ubound; ++idx) {
                JSValue js_el = JS_UNDEFINED;
                if (elem_vt == VT_VARIANT) {
                    VARIANT el;
                    VariantInit(&el);
                    if (SUCCEEDED(SafeArrayGetElement(psa, &idx, &el))) {
                        js_el = VariantToJs(el);
                        VariantClear(&el);
                    }
                } else if (elem_vt == VT_BSTR) {
                    BSTR b = nullptr;
                    if (SUCCEEDED(SafeArrayGetElement(psa, &idx, &b)) && b) {
                        std::string u8 = WideToUtf8(b, static_cast<int>(SysStringLen(b)));
                        js_el = JS_NewStringLen(ctx, u8.data(), u8.size());
                        SysFreeString(b);
                    }
                } else if (elem_vt == VT_I4) {
                    LONG v = 0;
                    if (SUCCEEDED(SafeArrayGetElement(psa, &idx, &v))) js_el = JS_NewInt32(ctx, v);
                } else if (elem_vt == VT_R4) {
                    float v = 0.0f;
                    if (SUCCEEDED(SafeArrayGetElement(psa, &idx, &v))) js_el = JS_NewFloat64(ctx, v);
                } else if (elem_vt == VT_R8) {
                    double v = 0.0;
                    if (SUCCEEDED(SafeArrayGetElement(psa, &idx, &v))) js_el = JS_NewFloat64(ctx, v);
                } else if (elem_vt == VT_DISPATCH) {
                    IDispatch* d = nullptr;
                    if (SUCCEEDED(SafeArrayGetElement(psa, &idx, &d)) && d) {
                        js_el = WrapComDispatch(d);
                        d->Release();
                    }
                }
                JS_SetPropertyUint32(ctx, arr, static_cast<uint32_t>(idx - lbound), js_el);
            }
            return arr;
        }

        switch (vt) {
            case VT_EMPTY: return JS_UNDEFINED;
            case VT_NULL:  return JS_NULL;
            case VT_BOOL:  return JS_NewBool(ctx, var.boolVal != VARIANT_FALSE);
            case VT_I1:    return JS_NewInt32(ctx, var.cVal);
            case VT_UI1:   return JS_NewInt32(ctx, var.bVal);
            case VT_I2:    return JS_NewInt32(ctx, var.iVal);
            case VT_UI2:   return JS_NewInt32(ctx, var.uiVal);
            case VT_I4:    return JS_NewInt32(ctx, var.lVal);
            case VT_UI4:   return JS_NewInt64(ctx, static_cast<int64_t>(var.ulVal));
            case VT_INT:   return JS_NewInt32(ctx, var.intVal);
            case VT_UINT:  return JS_NewInt64(ctx, static_cast<int64_t>(var.uintVal));
            case VT_I8:    return JS_NewInt64(ctx, var.llVal);
            case VT_UI8:   return JS_NewFloat64(ctx, static_cast<double>(var.ullVal));
            case VT_R4:    return JS_NewFloat64(ctx, var.fltVal);
            case VT_R8:    return JS_NewFloat64(ctx, var.dblVal);
            case VT_DATE:  return JS_NewFloat64(ctx, var.date);
            case VT_BSTR: {
                if (!var.bstrVal) return JS_NewString(ctx, "");
                std::string u8 = WideToUtf8(var.bstrVal, static_cast<int>(SysStringLen(var.bstrVal)));
                return JS_NewStringLen(ctx, u8.data(), u8.size());
            }
            case VT_DISPATCH:
                return WrapComDispatch(var.pdispVal);
            case VT_UNKNOWN: {
                if (!var.punkVal) return JS_NULL;
                IDispatch* pdisp = nullptr;
                if (SUCCEEDED(var.punkVal->QueryInterface(IID_IDispatch, reinterpret_cast<void**>(&pdisp))) && pdisp) {
                    JSValue v = WrapComDispatch(pdisp);
                    pdisp->Release();
                    return v;
                }
                return JS_NULL;
            }
            default: {
                VARIANT tmp;
                VariantInit(&tmp);
                if (SUCCEEDED(VariantChangeType(&tmp, const_cast<VARIANT*>(&var), 0, VT_BSTR)) && tmp.bstrVal) {
                    std::string u8 = WideToUtf8(tmp.bstrVal, static_cast<int>(SysStringLen(tmp.bstrVal)));
                    VariantClear(&tmp);
                    return JS_NewStringLen(ctx, u8.data(), u8.size());
                }
                VariantClear(&tmp);
                return JS_UNDEFINED;
            }
        }
    }

    void JsToVariant(JSValueConst val, VARIANT* out) {
        VariantInit(out);
        if (JS_IsUndefined(val)) {
            out->vt = VT_EMPTY;
            return;
        }
        if (JS_IsNull(val)) {
            out->vt = VT_DISPATCH;
            out->pdispVal = nullptr;
            return;
        }
        if (JS_IsBool(val)) {
            out->vt = VT_BOOL;
            out->boolVal = JS_ToBool(ctx, val) ? VARIANT_TRUE : VARIANT_FALSE;
            return;
        }
        if (JS_IsNumber(val)) {
            double d = 0.0;
            JS_ToFloat64(ctx, &d, val);
            int32_t i32 = static_cast<int32_t>(d);
            if (static_cast<double>(i32) == d && !std::signbit(d)) {
                out->vt = VT_I4;
                out->lVal = i32;
            } else {
                out->vt = VT_R8;
                out->dblVal = d;
            }
            return;
        }
        if (JS_IsString(val)) {
            size_t len = 0;
            const char* s = JS_ToCStringLen(ctx, &len, val);
            std::wstring ws = Utf8ToWide(s ? std::string(s, len) : std::string());
            if (s) JS_FreeCString(ctx, s);
            out->vt = VT_BSTR;
            out->bstrVal = SysAllocStringLen(ws.data(), static_cast<UINT>(ws.size()));
            return;
        }
        if (JS_IsArray(val)) {
            JSValue len_val = JS_GetPropertyStr(ctx, val, "length");
            int64_t len = 0;
            JS_ToInt64(ctx, &len, len_val);
            JS_FreeValue(ctx, len_val);
            if (len < 0) len = 0;
            SAFEARRAYBOUND sab{};
            sab.lLbound = 0;
            sab.cElements = static_cast<ULONG>(len);
            SAFEARRAY* psa = SafeArrayCreate(VT_VARIANT, 1, &sab);
            if (psa) {
                for (LONG i = 0; i < static_cast<LONG>(len); ++i) {
                    JSValue el = JS_GetPropertyUint32(ctx, val, static_cast<uint32_t>(i));
                    VARIANT vel;
                    JsToVariant(el, &vel);
                    JS_FreeValue(ctx, el);
                    SafeArrayPutElement(psa, &i, &vel);
                    VariantClear(&vel);
                }
                out->vt = VT_ARRAY | VT_VARIANT;
                out->parray = psa;
            }
            return;
        }
        if (IDispatch* pdisp = ExtractComDispatch(val)) {
            pdisp->AddRef();
            out->vt = VT_DISPATCH;
            out->pdispVal = pdisp;
            return;
        }
        // Fallback: stringify
        const char* s = JS_ToCString(ctx, val);
        std::wstring ws = Utf8ToWide(s ? s : "");
        if (s) JS_FreeCString(ctx, s);
        out->vt = VT_BSTR;
        out->bstrVal = SysAllocStringLen(ws.data(), static_cast<UINT>(ws.size()));
    }

    static HRESULT GetDispIdByUtf8(IDispatch* pdisp, const std::string& name, DISPID* out_id) {
        if (name.empty()) {
            *out_id = DISPID_VALUE;
            return S_OK;
        }
        std::wstring wname = Utf8ToWide(name);
        LPOLESTR pnames[1] = { wname.data() };
        return pdisp->GetIDsOfNames(IID_NULL, pnames, 1, LOCALE_USER_DEFAULT, out_id);
    }

    // Native helpers called by JS Proxy & transpiled VBScript on Windows
    static JSValue JsComGet(JSContext* ctx, JSValueConst /*this_val*/, int argc, JSValueConst* argv) {
        auto* self = static_cast<Impl*>(JS_GetContextOpaque(ctx));
        if (!self || argc < 2) return JS_UNDEFINED;
        IDispatch* pdisp = self->ExtractComDispatch(argv[0]);
        const char* pname = JS_ToCString(ctx, argv[1]);
        if (!pdisp || !pname) {
            if (pname) JS_FreeCString(ctx, pname);
            return JS_UNDEFINED;
        }
        std::string name(pname);
        JS_FreeCString(ctx, pname);

        DISPID dispid = DISPID_UNKNOWN;
        HRESULT hr = GetDispIdByUtf8(pdisp, name, &dispid);
        if (FAILED(hr)) return JS_UNDEFINED;

        DISPPARAMS dp{};
        VARIANT res;
        VariantInit(&res);
        EXCEPINFO ei{};
        UINT arg_err = 0;
        hr = pdisp->Invoke(dispid, IID_NULL, LOCALE_USER_DEFAULT,
                           DISPATCH_PROPERTYGET, &dp, &res, &ei, &arg_err);
        if (SUCCEEDED(hr)) {
            JSValue js_res = self->VariantToJs(res);
            VariantClear(&res);
            return js_res;
        }
        VariantClear(&res);
        SysFreeString(ei.bstrSource);
        SysFreeString(ei.bstrDescription);
        SysFreeString(ei.bstrHelpFile);

        // Not a 0-arg readable property -> return a bound JS method closure for native JS calls!
        std::string snippet =
            "(function(raw, name){ return function(...a){ return __vbs_com_invoke(raw, name, a); }; })";
        JSValue factory = JS_Eval(ctx, snippet.c_str(), snippet.size(), "<com-method>", JS_EVAL_TYPE_GLOBAL);
        JSValue call_args[2] = { JS_DupValue(ctx, argv[0]), JS_NewStringLen(ctx, name.data(), name.size()) };
        JSValue bound = JS_Call(ctx, factory, JS_UNDEFINED, 2, call_args);
        JS_FreeValue(ctx, call_args[0]);
        JS_FreeValue(ctx, call_args[1]);
        JS_FreeValue(ctx, factory);
        return bound;
    }

    static JSValue JsComPut(JSContext* ctx, JSValueConst /*this_val*/, int argc, JSValueConst* argv) {
        auto* self = static_cast<Impl*>(JS_GetContextOpaque(ctx));
        if (!self || argc < 3) return JS_UNDEFINED;
        IDispatch* pdisp = self->ExtractComDispatch(argv[0]);
        const char* pname = JS_ToCString(ctx, argv[1]);
        if (!pdisp || !pname) {
            if (pname) JS_FreeCString(ctx, pname);
            return JS_ThrowTypeError(ctx, "Invalid COM object in property set");
        }
        std::string name(pname);
        JS_FreeCString(ctx, pname);

        DISPID dispid = DISPID_UNKNOWN;
        HRESULT hr = GetDispIdByUtf8(pdisp, name, &dispid);
        if (FAILED(hr)) {
            return JS_ThrowTypeError(ctx, "COM member '%s' not found", name.c_str());
        }

        VARIANT v;
        self->JsToVariant(argv[2], &v);
        DISPID dispid_put = DISPID_PROPERTYPUT;
        DISPPARAMS dp{};
        dp.rgvarg = &v;
        dp.rgdispidNamedArgs = &dispid_put;
        dp.cArgs = 1;
        dp.cNamedArgs = 1;

        WORD flag = (v.vt == VT_DISPATCH || v.vt == VT_UNKNOWN)
                        ? DISPATCH_PROPERTYPUTREF
                        : DISPATCH_PROPERTYPUT;
        EXCEPINFO ei{};
        UINT arg_err = 0;
        hr = pdisp->Invoke(dispid, IID_NULL, LOCALE_USER_DEFAULT, flag, &dp, nullptr, &ei, &arg_err);
        if (FAILED(hr) && flag == DISPATCH_PROPERTYPUTREF) {
            SysFreeString(ei.bstrSource);
            SysFreeString(ei.bstrDescription);
            SysFreeString(ei.bstrHelpFile);
            memset(&ei, 0, sizeof(ei));
            hr = pdisp->Invoke(dispid, IID_NULL, LOCALE_USER_DEFAULT,
                               DISPATCH_PROPERTYPUT, &dp, nullptr, &ei, &arg_err);
        }
        VariantClear(&v);
        if (FAILED(hr)) {
            std::string desc = ei.bstrDescription ? WideToUtf8(ei.bstrDescription) : "";
            SysFreeString(ei.bstrSource);
            SysFreeString(ei.bstrDescription);
            SysFreeString(ei.bstrHelpFile);
            return JS_ThrowInternalError(ctx, "COM put '%s' failed (0x%08lX): %s",
                                         name.c_str(), static_cast<unsigned long>(hr), desc.c_str());
        }
        return JS_UNDEFINED;
    }

    static JSValue JsComPutIndexed(JSContext* ctx, JSValueConst /*this_val*/, int argc, JSValueConst* argv) {
        auto* self = static_cast<Impl*>(JS_GetContextOpaque(ctx));
        if (!self || argc < 4) return JS_UNDEFINED;
        IDispatch* pdisp = self->ExtractComDispatch(argv[0]);
        const char* pname = JS_ToCString(ctx, argv[1]);
        if (!pdisp || !pname) {
            if (pname) JS_FreeCString(ctx, pname);
            return JS_ThrowTypeError(ctx, "Invalid COM object in indexed property set");
        }
        std::string name(pname);
        JS_FreeCString(ctx, pname);

        DISPID dispid = DISPID_UNKNOWN;
        HRESULT hr = GetDispIdByUtf8(pdisp, name, &dispid);
        if (FAILED(hr)) {
            return JS_ThrowTypeError(ctx, "COM member '%s' not found", name.c_str());
        }

        JSValue len_val = JS_GetPropertyStr(ctx, argv[2], "length");
        int64_t idx_count = 0;
        JS_ToInt64(ctx, &idx_count, len_val);
        JS_FreeValue(ctx, len_val);
        if (idx_count < 0) idx_count = 0;

        // COM rgvarg layout for indexed property put:
        // rgvarg[0] = value (named DISPID_PROPERTYPUT)
        // rgvarg[1..idx_count] = index args in reverse order
        std::vector<VARIANT> vargs(static_cast<size_t>(idx_count) + 1);
        for (auto& v : vargs) VariantInit(&v);
        self->JsToVariant(argv[3], &vargs[0]);
        for (int64_t i = 0; i < idx_count; ++i) {
            JSValue el = JS_GetPropertyUint32(ctx, argv[2], static_cast<uint32_t>(i));
            self->JsToVariant(el, &vargs[static_cast<size_t>(idx_count - i)]);
            JS_FreeValue(ctx, el);
        }

        DISPID dispid_put = DISPID_PROPERTYPUT;
        DISPPARAMS dp{};
        dp.rgvarg = vargs.data();
        dp.rgdispidNamedArgs = &dispid_put;
        dp.cArgs = static_cast<UINT>(vargs.size());
        dp.cNamedArgs = 1;

        WORD flag = (vargs[0].vt == VT_DISPATCH || vargs[0].vt == VT_UNKNOWN)
                        ? DISPATCH_PROPERTYPUTREF
                        : DISPATCH_PROPERTYPUT;
        EXCEPINFO ei{};
        UINT arg_err = 0;
        hr = pdisp->Invoke(dispid, IID_NULL, LOCALE_USER_DEFAULT, flag, &dp, nullptr, &ei, &arg_err);
        if (FAILED(hr) && flag == DISPATCH_PROPERTYPUTREF) {
            SysFreeString(ei.bstrSource);
            SysFreeString(ei.bstrDescription);
            SysFreeString(ei.bstrHelpFile);
            memset(&ei, 0, sizeof(ei));
            hr = pdisp->Invoke(dispid, IID_NULL, LOCALE_USER_DEFAULT,
                               DISPATCH_PROPERTYPUT, &dp, nullptr, &ei, &arg_err);
        }
        for (auto& v : vargs) VariantClear(&v);
        if (FAILED(hr)) {
            std::string desc = ei.bstrDescription ? WideToUtf8(ei.bstrDescription) : "";
            SysFreeString(ei.bstrSource);
            SysFreeString(ei.bstrDescription);
            SysFreeString(ei.bstrHelpFile);
            return JS_ThrowInternalError(ctx, "COM indexed put '%s' failed (0x%08lX): %s",
                                         name.c_str(), static_cast<unsigned long>(hr), desc.c_str());
        }
        return JS_UNDEFINED;
    }

    static JSValue JsComInvoke(JSContext* ctx, JSValueConst /*this_val*/, int argc, JSValueConst* argv) {
        auto* self = static_cast<Impl*>(JS_GetContextOpaque(ctx));
        if (!self || argc < 3) return JS_UNDEFINED;
        IDispatch* pdisp = self->ExtractComDispatch(argv[0]);
        const char* pname = JS_ToCString(ctx, argv[1]);
        if (!pdisp || !pname) {
            if (pname) JS_FreeCString(ctx, pname);
            return JS_ThrowTypeError(ctx, "Invalid COM object in invoke");
        }
        std::string name(pname);
        JS_FreeCString(ctx, pname);

        DISPID dispid = DISPID_UNKNOWN;
        HRESULT hr = GetDispIdByUtf8(pdisp, name, &dispid);
        if (FAILED(hr)) {
            return JS_ThrowTypeError(ctx, "COM method '%s' not found", name.c_str());
        }

        JSValue len_val = JS_GetPropertyStr(ctx, argv[2], "length");
        int64_t n = 0;
        JS_ToInt64(ctx, &n, len_val);
        JS_FreeValue(ctx, len_val);
        if (n < 0) n = 0;

        std::vector<VARIANT> vargs(static_cast<size_t>(n));
        for (auto& v : vargs) VariantInit(&v);
        for (int64_t i = 0; i < n; ++i) {
            JSValue el = JS_GetPropertyUint32(ctx, argv[2], static_cast<uint32_t>(i));
            // COM DISPPARAMS arguments are ordered in reverse!
            self->JsToVariant(el, &vargs[static_cast<size_t>(n - 1 - i)]);
            JS_FreeValue(ctx, el);
        }

        DISPPARAMS dp{};
        dp.rgvarg = vargs.empty() ? nullptr : vargs.data();
        dp.cArgs = static_cast<UINT>(vargs.size());

        VARIANT res;
        VariantInit(&res);
        EXCEPINFO ei{};
        UINT arg_err = 0;
        hr = pdisp->Invoke(dispid, IID_NULL, LOCALE_USER_DEFAULT,
                           DISPATCH_METHOD | DISPATCH_PROPERTYGET, &dp, &res, &ei, &arg_err);
        for (auto& v : vargs) VariantClear(&v);
        if (FAILED(hr)) {
            VariantClear(&res);
            std::string desc = ei.bstrDescription ? WideToUtf8(ei.bstrDescription) : "";
            SysFreeString(ei.bstrSource);
            SysFreeString(ei.bstrDescription);
            SysFreeString(ei.bstrHelpFile);
            return JS_ThrowInternalError(ctx, "COM invoke '%s' failed (0x%08lX): %s",
                                         name.c_str(), static_cast<unsigned long>(hr), desc.c_str());
        }
        JSValue js_res = self->VariantToJs(res);
        VariantClear(&res);
        return js_res;
    }

    static JSValue JsComEnum(JSContext* ctx, JSValueConst /*this_val*/, int argc, JSValueConst* argv) {
        auto* self = static_cast<Impl*>(JS_GetContextOpaque(ctx));
        JSValue out = JS_NewArray(ctx);
        if (!self || argc < 1) return out;
        IDispatch* pdisp = self->ExtractComDispatch(argv[0]);
        if (!pdisp) return out;

        DISPPARAMS dp{};
        VARIANT res;
        VariantInit(&res);
        HRESULT hr = pdisp->Invoke(DISPID_NEWENUM, IID_NULL, LOCALE_USER_DEFAULT,
                                   DISPATCH_PROPERTYGET | DISPATCH_METHOD, &dp, &res, nullptr, nullptr);
        if (SUCCEEDED(hr) && (res.vt == VT_UNKNOWN || res.vt == VT_DISPATCH)) {
            IUnknown* punk = (res.vt == VT_DISPATCH) ? static_cast<IUnknown*>(res.pdispVal) : res.punkVal;
            IEnumVARIANT* penum = nullptr;
            if (punk && SUCCEEDED(punk->QueryInterface(IID_IEnumVARIANT, reinterpret_cast<void**>(&penum))) && penum) {
                uint32_t idx = 0;
                constexpr uint32_t kMaxItems = 100000;
                while (idx < kMaxItems) {
                    VARIANT item;
                    VariantInit(&item);
                    ULONG fetched = 0;
                    HRESULT nhr = penum->Next(1, &item, &fetched);
                    if (nhr != S_OK || fetched == 0) {
                        VariantClear(&item);
                        break;
                    }
                    JS_SetPropertyUint32(ctx, out, idx++, self->VariantToJs(item));
                    VariantClear(&item);
                }
                penum->Release();
            }
        }
        VariantClear(&res);
        return out;
    }

    static JSValue JsComIs(JSContext* ctx, JSValueConst /*this_val*/, int argc, JSValueConst* argv) {
        auto* self = static_cast<Impl*>(JS_GetContextOpaque(ctx));
        if (!self || argc < 2) return JS_NewBool(ctx, false);
        bool a_null = JS_IsNull(argv[0]) || JS_IsUndefined(argv[0]);
        bool b_null = JS_IsNull(argv[1]) || JS_IsUndefined(argv[1]);
        if (a_null && b_null) return JS_NewBool(ctx, true);
        if (a_null || b_null) return JS_NewBool(ctx, false);

        IDispatch* da = self->ExtractComDispatch(argv[0]);
        IDispatch* db = self->ExtractComDispatch(argv[1]);
        if (da && db) {
            IUnknown* ua = nullptr;
            IUnknown* ub = nullptr;
            da->QueryInterface(IID_IUnknown, reinterpret_cast<void**>(&ua));
            db->QueryInterface(IID_IUnknown, reinterpret_cast<void**>(&ub));
            bool eq = (ua != nullptr && ua == ub);
            if (ua) ua->Release();
            if (ub) ub->Release();
            return JS_NewBool(ctx, eq);
        }
        return JS_NewBool(ctx, JS_IsStrictEqual(ctx, argv[0], argv[1]));
    }
#endif  // _WIN32
};

QjsRuntime::QjsRuntime() : impl_(std::make_unique<Impl>()) {}

QjsRuntime::~QjsRuntime() { Close(); }

bool QjsRuntime::Initialize() {
    Close();
    impl_->rt = JS_NewRuntime();
    if (!impl_->rt) {
        impl_->last_error = {true, false, "JS_NewRuntime failed", "", 0};
        return false;
    }
    JS_SetMemoryLimit(impl_->rt, 64 * 1024 * 1024);
    JS_SetMaxStackSize(impl_->rt, 2 * 1024 * 1024);
    JS_SetInterruptHandler(impl_->rt, &Impl::InterruptHandler, impl_.get());

    impl_->ctx = JS_NewContext(impl_->rt);
    if (!impl_->ctx) {
        JS_FreeRuntime(impl_->rt);
        impl_->rt = nullptr;
        impl_->last_error = {true, false, "JS_NewContext failed", "", 0};
        return false;
    }
    JS_SetContextOpaque(impl_->ctx, impl_.get());

#ifdef _WIN32
    if (Impl::GlobalComClassId() == 0) {
        JS_NewClassID(impl_->rt, &Impl::GlobalComClassId());
    }
    JSClassDef com_class_def{};
    com_class_def.class_name = "VWComObject";
    com_class_def.finalizer = &Impl::ComFinalizer;
    JS_NewClass(impl_->rt, Impl::GlobalComClassId(), &com_class_def);

    JSValue global = JS_GetGlobalObject(impl_->ctx);
    JS_SetPropertyStr(impl_->ctx, global, "__vbs_com_get",
                      JS_NewCFunction(impl_->ctx, &Impl::JsComGet, "__vbs_com_get", 2));
    JS_SetPropertyStr(impl_->ctx, global, "__vbs_com_put",
                      JS_NewCFunction(impl_->ctx, &Impl::JsComPut, "__vbs_com_put", 3));
    JS_SetPropertyStr(impl_->ctx, global, "__vbs_com_put_indexed",
                      JS_NewCFunction(impl_->ctx, &Impl::JsComPutIndexed, "__vbs_com_put_indexed", 4));
    JS_SetPropertyStr(impl_->ctx, global, "__vbs_com_invoke",
                      JS_NewCFunction(impl_->ctx, &Impl::JsComInvoke, "__vbs_com_invoke", 3));
    JS_SetPropertyStr(impl_->ctx, global, "__vbs_com_enum",
                      JS_NewCFunction(impl_->ctx, &Impl::JsComEnum, "__vbs_com_enum", 1));
    JS_SetPropertyStr(impl_->ctx, global, "__vbs_com_is",
                      JS_NewCFunction(impl_->ctx, &Impl::JsComIs, "__vbs_com_is", 2));
    JS_FreeValue(impl_->ctx, global);
#endif

    // Install VBScript runtime prelude (split in two parts to stay under MSVC C2026 16KB string literal limit)
    for (const char* part : { kVbsPreludePart1, kVbsPreludePart2 }) {
        JSValue res = JS_Eval(impl_->ctx, part, std::strlen(part),
                              "<vbs_prelude>", JS_EVAL_TYPE_GLOBAL);
        if (JS_IsException(res)) {
            impl_->CaptureException();
            Close();
            return false;
        }
        JS_FreeValue(impl_->ctx, res);
    }
    ClearError();
    return true;
}

void QjsRuntime::Close() {
    if (impl_->ctx) {
        JS_FreeContext(impl_->ctx);
        impl_->ctx = nullptr;
    }
    if (impl_->rt) {
        JS_FreeRuntime(impl_->rt);
        impl_->rt = nullptr;
    }
    impl_->host_callbacks.clear();
#ifdef _WIN32
    impl_->dispid_names.clear();
    impl_->name_to_dispid.clear();
#endif
}

bool QjsRuntime::IsInitialized() const {
    return impl_->ctx != nullptr;
}

void QjsRuntime::SetDefaultTimeoutMs(int timeout_ms) {
    impl_->default_timeout_ms = timeout_ms;
}

int QjsRuntime::GetDefaultTimeoutMs() const {
    return impl_->default_timeout_ms;
}

bool QjsRuntime::LoadCode(const std::string& code, ScriptLanguage lang,
                          const std::string& filename, int timeout_ms) {
    if (!IsInitialized() && !Initialize()) return false;
    ClearError();

    ScriptLanguage effective = lang;
    if (effective == ScriptLanguage::Auto) {
        if (EndsWithInsensitive(filename, ".js") || EndsWithInsensitive(filename, ".mjs")) {
            effective = ScriptLanguage::JavaScript;
        } else {
            effective = ScriptLanguage::VBScript;
        }
    }

    std::string js_code;
    if (effective == ScriptLanguage::VBScript) {
        TranspileOptions opts;
        opts.filename = filename;
        opts.register_exports = true;
        TranspileResult tr = TranspileVBScriptToJS(code, opts);
        if (!tr.ok) {
            impl_->last_error = {true, false,
                                 "VBScript transpile error at line " + std::to_string(tr.error_line) +
                                     ", col " + std::to_string(tr.error_col) + ": " + tr.error_message,
                                 "", tr.error_line};
            return false;
        }
        js_code = std::move(tr.js_code);
    } else {
        js_code = EnsureUtf8(code);
    }

    Impl::WatchdogGuard guard(impl_.get(), timeout_ms);
    JSValue res = JS_Eval(impl_->ctx, js_code.data(), js_code.size(),
                          filename.c_str(), JS_EVAL_TYPE_GLOBAL);
    if (JS_IsException(res)) {
        impl_->CaptureException();
        return false;
    }
    JS_FreeValue(impl_->ctx, res);
    return true;
}

bool QjsRuntime::LoadFile(const std::string& path, ScriptLanguage lang, int timeout_ms) {
    std::string content;
    if (!ReadWholeFile(path, &content)) {
        impl_->last_error = {true, false, "Failed to read script file: " + path, "", 0};
        return false;
    }

    ScriptLanguage effective = lang;
    if (effective == ScriptLanguage::Auto) {
        effective = (EndsWithInsensitive(path, ".js") || EndsWithInsensitive(path, ".mjs"))
                        ? ScriptLanguage::JavaScript
                        : ScriptLanguage::VBScript;
    }

    if (effective == ScriptLanguage::VBScript) {
        TranspileOptions opts;
        opts.filename = path;
        opts.register_exports = true;
        TranspileResult tr = TranspileVBScriptToJS(content, opts);
        if (!tr.ok) {
            impl_->last_error = {true, false,
                                 "VBScript transpile error in " + path + " at line " +
                                     std::to_string(tr.error_line) + ": " + tr.error_message,
                                 "", tr.error_line};
            return false;
        }
        // Load $INCLUDE / #include files first relative to this file
        std::filesystem::path base_dir = std::filesystem::path(path).parent_path();
        for (const auto& inc : tr.includes) {
            std::filesystem::path inc_path(inc);
            if (inc_path.is_relative()) inc_path = base_dir / inc_path;
            if (!LoadFile(inc_path.string(), ScriptLanguage::Auto, timeout_ms)) return false;
        }
        return LoadCode(tr.js_code, ScriptLanguage::JavaScript, path, timeout_ms);
    }
    return LoadCode(content, ScriptLanguage::JavaScript, path, timeout_ms);
}

bool QjsRuntime::CompileCheckJS(const std::string& js_code, const std::string& filename) {
    if (!IsInitialized() && !Initialize()) return false;
    ClearError();
    JSValue fn = JS_Eval(impl_->ctx, js_code.data(), js_code.size(),
                         filename.c_str(), JS_EVAL_TYPE_GLOBAL | JS_EVAL_FLAG_COMPILE_ONLY);
    if (JS_IsException(fn)) {
        impl_->CaptureException();
        return false;
    }
    JS_FreeValue(impl_->ctx, fn);
    return true;
}

bool QjsRuntime::EvalToString(const std::string& code, ScriptLanguage lang,
                              std::string* out_result, int timeout_ms) {
    if (!IsInitialized() && !Initialize()) return false;
    ClearError();

    std::string js_code;
    if (lang == ScriptLanguage::VBScript) {
        // First try expression mode; if it fails (it's a statement), fall back to statement mode.
        TranspileOptions expr_opts;
        expr_opts.expression_mode = true;
        expr_opts.register_exports = false;
        TranspileResult tr = TranspileVBScriptToJS(code, expr_opts);
        if (!tr.ok) {
            TranspileOptions stmt_opts;
            stmt_opts.expression_mode = false;
            stmt_opts.register_exports = true;
            tr = TranspileVBScriptToJS(code, stmt_opts);
            if (!tr.ok) {
                impl_->last_error = {true, false, tr.error_message, "", tr.error_line};
                return false;
            }
        }
        js_code = std::move(tr.js_code);
    } else {
        js_code = EnsureUtf8(code);
    }

    Impl::WatchdogGuard guard(impl_.get(), timeout_ms);
    JSValue val = JS_Eval(impl_->ctx, js_code.data(), js_code.size(),
                          "<eval>", JS_EVAL_TYPE_GLOBAL);
    if (JS_IsException(val)) {
        impl_->CaptureException();
        return false;
    }
    if (out_result) {
        if (JS_IsUndefined(val)) {
            out_result->clear();
        } else {
            const char* s = JS_ToCString(impl_->ctx, val);
            *out_result = s ? s : "";
            if (s) JS_FreeCString(impl_->ctx, s);
        }
    }
    JS_FreeValue(impl_->ctx, val);
    return true;
}

bool QjsRuntime::CallFunctionJson(const std::string& name,
                                  const std::vector<std::string>& json_args,
                                  std::string* out_json_result,
                                  int timeout_ms) {
    if (!IsInitialized()) {
        impl_->last_error = {true, false, "QjsRuntime not initialized", "", 0};
        return false;
    }
    ClearError();

    JSValue fn = impl_->LookupProcedure(name);
    if (!JS_IsFunction(impl_->ctx, fn)) {
        JS_FreeValue(impl_->ctx, fn);
        impl_->last_error = {true, false, "Procedure not found: " + name, "", 0};
        return false;
    }

    std::vector<JSValue> argv;
    argv.reserve(json_args.size());
    for (const auto& j : json_args) {
        JSValue v = JS_ParseJSON(impl_->ctx, j.data(), j.size(), "<arg>");
        if (JS_IsException(v)) {
            impl_->CaptureException();
            for (auto& prev : argv) JS_FreeValue(impl_->ctx, prev);
            JS_FreeValue(impl_->ctx, fn);
            return false;
        }
        argv.push_back(v);
    }

    // Bind JS `this` to World.This when available so native JS inline methods
    // can access `this.Name`, `this.Description`, etc. just like V-Worlds VBScript.
    JSValue this_val = JS_UNDEFINED;
    {
        JSValue global = JS_GetGlobalObject(impl_->ctx);
        JSValue world_obj = JS_GetPropertyStr(impl_->ctx, global, "World");
        if (JS_IsUndefined(world_obj) || JS_IsNull(world_obj)) {
            JS_FreeValue(impl_->ctx, world_obj);
            world_obj = JS_GetPropertyStr(impl_->ctx, global, "world");
        }
        if (JS_IsObject(world_obj)) {
            JSValue cur_this = JS_GetPropertyStr(impl_->ctx, world_obj, "This");
            if (JS_IsException(cur_this)) {
                JSValue exc = JS_GetException(impl_->ctx);
                JS_FreeValue(impl_->ctx, exc);
            } else if (!JS_IsUndefined(cur_this) && !JS_IsNull(cur_this)) {
                this_val = cur_this;
            } else {
                JS_FreeValue(impl_->ctx, cur_this);
            }
        }
        JS_FreeValue(impl_->ctx, world_obj);
        JS_FreeValue(impl_->ctx, global);
    }

    Impl::WatchdogGuard guard(impl_.get(), timeout_ms);
    JSValue res = JS_Call(impl_->ctx, fn, this_val,
                          static_cast<int>(argv.size()),
                          argv.empty() ? nullptr : argv.data());
    JS_FreeValue(impl_->ctx, this_val);
    for (auto& a : argv) JS_FreeValue(impl_->ctx, a);
    JS_FreeValue(impl_->ctx, fn);

    if (JS_IsException(res)) {
        impl_->CaptureException();
        return false;
    }

    if (out_json_result) {
        if (JS_IsUndefined(res)) {
            *out_json_result = "null";
        } else {
            JSValue jstr = JS_JSONStringify(impl_->ctx, res, JS_UNDEFINED, JS_UNDEFINED);
            if (JS_IsException(jstr)) {
                JSValue exc = JS_GetException(impl_->ctx);
                JS_FreeValue(impl_->ctx, exc);
                const char* s = JS_ToCString(impl_->ctx, res);
                *out_json_result = s ? s : "null";
                if (s) JS_FreeCString(impl_->ctx, s);
            } else {
                const char* s = JS_ToCString(impl_->ctx, jstr);
                *out_json_result = s ? s : "null";
                if (s) JS_FreeCString(impl_->ctx, s);
                JS_FreeValue(impl_->ctx, jstr);
            }
        }
    }
    JS_FreeValue(impl_->ctx, res);
    return true;
}

bool QjsRuntime::SetGlobalJson(const std::string& name, const std::string& json_expr) {
    if (!IsInitialized() && !Initialize()) return false;
    ClearError();
    JSValue val = JS_ParseJSON(impl_->ctx, json_expr.data(), json_expr.size(), "<global>");
    if (JS_IsException(val)) {
        impl_->CaptureException();
        return false;
    }
    JSValue global = JS_GetGlobalObject(impl_->ctx);
    JS_SetPropertyStr(impl_->ctx, global, name.c_str(), JS_DupValue(impl_->ctx, val));
    std::string low = MangleVbsIdentifier(name);
    if (low != name) {
        JS_SetPropertyStr(impl_->ctx, global, low.c_str(), JS_DupValue(impl_->ctx, val));
    }
    JS_FreeValue(impl_->ctx, val);
    JS_FreeValue(impl_->ctx, global);
    return true;
}

bool QjsRuntime::RegisterHostCallback(const std::string& name, HostCallback cb) {
    if (!IsInitialized() && !Initialize()) return false;
    int magic = static_cast<int>(impl_->host_callbacks.size());
    impl_->host_callbacks.push_back(std::move(cb));

    JSValue fn = JS_NewCFunctionMagic(impl_->ctx, &Impl::HostCallbackTrampoline,
                                      name.c_str(), 0, JS_CFUNC_generic_magic, magic);
    JSValue global = JS_GetGlobalObject(impl_->ctx);
    JS_SetPropertyStr(impl_->ctx, global, name.c_str(), JS_DupValue(impl_->ctx, fn));
    std::string low = MangleVbsIdentifier(name);
    if (low != name) {
        JS_SetPropertyStr(impl_->ctx, global, low.c_str(), JS_DupValue(impl_->ctx, fn));
    }
    JS_FreeValue(impl_->ctx, fn);
    JS_FreeValue(impl_->ctx, global);
    return true;
}

bool QjsRuntime::HasProcedure(const std::string& name) const {
    if (!IsInitialized()) return false;
    JSValue fn = impl_->LookupProcedure(name);
    bool ok = JS_IsFunction(impl_->ctx, fn);
    JS_FreeValue(impl_->ctx, fn);
    return ok;
}

std::vector<std::string> QjsRuntime::ListProcedures() const {
    std::vector<std::string> out;
    if (!IsInitialized()) return out;
    JSValue global = JS_GetGlobalObject(impl_->ctx);
    JSValue exports_obj = JS_GetPropertyStr(impl_->ctx, global, "__vbs_exports");
    if (JS_IsObject(exports_obj)) {
        JSPropertyEnum* props = nullptr;
        uint32_t len = 0;
        if (JS_GetOwnPropertyNames(impl_->ctx, &props, &len, exports_obj, JS_GPN_STRING_MASK) == 0) {
            for (uint32_t i = 0; i < len; ++i) {
                const char* key = JS_AtomToCString(impl_->ctx, props[i].atom);
                if (key) {
                    out.emplace_back(key);
                    JS_FreeCString(impl_->ctx, key);
                }
                JS_FreeAtom(impl_->ctx, props[i].atom);
            }
            js_free(impl_->ctx, props);
        }
    }
    JS_FreeValue(impl_->ctx, exports_obj);
    JS_FreeValue(impl_->ctx, global);
    return out;
}

const RuntimeError& QjsRuntime::GetLastError() const {
    return impl_->last_error;
}

void QjsRuntime::ClearError() {
    impl_->last_error = RuntimeError{};
}

#ifdef _WIN32

bool QjsRuntime::AddNamedComObject(const std::string& name, IUnknown* punk) {
    if (!IsInitialized() && !Initialize()) return false;
    if (!punk) return false;
    IDispatch* pdisp = nullptr;
    HRESULT hr = punk->QueryInterface(IID_IDispatch, reinterpret_cast<void**>(&pdisp));
    if (FAILED(hr) || !pdisp) return false;

    JSValue proxy = impl_->WrapComDispatch(pdisp);
    pdisp->Release();
    if (JS_IsException(proxy)) {
        impl_->CaptureException();
        return false;
    }

    JSValue global = JS_GetGlobalObject(impl_->ctx);
    JS_SetPropertyStr(impl_->ctx, global, name.c_str(), JS_DupValue(impl_->ctx, proxy));
    std::string mangled = MangleVbsIdentifier(name);
    if (mangled != name) {
        JS_SetPropertyStr(impl_->ctx, global, mangled.c_str(), JS_DupValue(impl_->ctx, proxy));
    }
    JS_FreeValue(impl_->ctx, proxy);
    JS_FreeValue(impl_->ctx, global);
    return true;
}

HRESULT QjsRuntime::InvokeByNameCom(const std::wstring& name,
                                    DISPPARAMS* pdispparams,
                                    VARIANT* pvarResult,
                                    int timeout_ms) {
    if (!IsInitialized()) return E_FAIL;
    ClearError();
    if (pvarResult) VariantClear(pvarResult);

    std::string utf8_name = WideToUtf8(name.c_str(), static_cast<int>(name.size()));
    JSValue fn = impl_->LookupProcedure(utf8_name);
    if (!JS_IsFunction(impl_->ctx, fn)) {
        JS_FreeValue(impl_->ctx, fn);
        impl_->last_error = {true, false, "Procedure not found: " + utf8_name, "", 0};
        return DISP_E_UNKNOWNNAME;
    }

    std::vector<JSValue> argv;
    if (pdispparams && pdispparams->cArgs > 0 && pdispparams->rgvarg) {
        argv.reserve(pdispparams->cArgs);
        // COM DISPPARAMS stores arguments in reverse order
        for (UINT i = 0; i < pdispparams->cArgs; ++i) {
            UINT com_idx = pdispparams->cArgs - 1 - i;
            argv.push_back(impl_->VariantToJs(pdispparams->rgvarg[com_idx]));
        }
    }

    // Bind JS `this` to World.This when available so native JS inline methods
    // can access `this.Name`, `this.Description`, etc. just like V-Worlds VBScript.
    JSValue this_val = JS_UNDEFINED;
    {
        JSValue global = JS_GetGlobalObject(impl_->ctx);
        JSValue world_obj = JS_GetPropertyStr(impl_->ctx, global, "World");
        if (JS_IsUndefined(world_obj) || JS_IsNull(world_obj)) {
            JS_FreeValue(impl_->ctx, world_obj);
            world_obj = JS_GetPropertyStr(impl_->ctx, global, "world");
        }
        if (JS_IsObject(world_obj)) {
            JSValue cur_this = JS_GetPropertyStr(impl_->ctx, world_obj, "This");
            if (JS_IsException(cur_this)) {
                JSValue exc = JS_GetException(impl_->ctx);
                JS_FreeValue(impl_->ctx, exc);
            } else if (!JS_IsUndefined(cur_this) && !JS_IsNull(cur_this)) {
                this_val = cur_this;
            } else {
                JS_FreeValue(impl_->ctx, cur_this);
            }
        }
        JS_FreeValue(impl_->ctx, world_obj);
        JS_FreeValue(impl_->ctx, global);
    }

    Impl::WatchdogGuard guard(impl_.get(), timeout_ms);
    JSValue res = JS_Call(impl_->ctx, fn, this_val,
                          static_cast<int>(argv.size()),
                          argv.empty() ? nullptr : argv.data());
    JS_FreeValue(impl_->ctx, this_val);
    for (auto& a : argv) JS_FreeValue(impl_->ctx, a);
    JS_FreeValue(impl_->ctx, fn);

    if (JS_IsException(res)) {
        impl_->CaptureException();
        return impl_->last_error.timed_out ? E_ABORT : DISP_E_EXCEPTION;
    }

    if (pvarResult) {
        impl_->JsToVariant(res, pvarResult);
    }
    JS_FreeValue(impl_->ctx, res);
    return S_OK;
}

HRESULT QjsRuntime::EvalScriptletCom(const std::string& code, ScriptLanguage lang,
                                     VARIANT* pvarResult, int timeout_ms) {
    if (!IsInitialized() && !Initialize()) return E_FAIL;
    ClearError();
    if (pvarResult) VariantClear(pvarResult);

    std::string js_code;
    if (lang == ScriptLanguage::VBScript) {
        TranspileResult tr;
        if (pvarResult != nullptr) {
            TranspileOptions expr_opts;
            expr_opts.expression_mode = true;
            expr_opts.register_exports = false;
            tr = TranspileVBScriptToJS(code, expr_opts);
        }
        if (!tr.ok) {
            TranspileOptions stmt_opts;
            stmt_opts.expression_mode = false;
            stmt_opts.register_exports = true;
            tr = TranspileVBScriptToJS(code, stmt_opts);
            if (!tr.ok) {
                impl_->last_error = {true, false, tr.error_message, "", tr.error_line};
                return E_FAIL;
            }
        }
        js_code = std::move(tr.js_code);
    } else {
        js_code = EnsureUtf8(code);
    }

    Impl::WatchdogGuard guard(impl_.get(), timeout_ms);
    JSValue res = JS_Eval(impl_->ctx, js_code.data(), js_code.size(),
                          "<scriptlet>", JS_EVAL_TYPE_GLOBAL);
    if (JS_IsException(res)) {
        impl_->CaptureException();
        return impl_->last_error.timed_out ? E_ABORT : DISP_E_EXCEPTION;
    }
    if (pvarResult) {
        impl_->JsToVariant(res, pvarResult);
    }
    JS_FreeValue(impl_->ctx, res);
    return S_OK;
}

bool QjsRuntime::GetDispIdForName(const std::wstring& name, DISPID* out_dispid) {
    if (!out_dispid) return false;
    std::string utf8 = ToLowerAscii(WideToUtf8(name.c_str(), static_cast<int>(name.size())));
    if (!HasProcedure(utf8)) return false;
    auto it = impl_->name_to_dispid.find(utf8);
    if (it != impl_->name_to_dispid.end()) {
        *out_dispid = it->second;
        return true;
    }
    DISPID id = static_cast<DISPID>(impl_->dispid_names.size() + 1);
    impl_->dispid_names.push_back(utf8);
    impl_->name_to_dispid[utf8] = id;
    *out_dispid = id;
    return true;
}

HRESULT QjsRuntime::InvokeByDispIdCom(DISPID dispid,
                                      DISPPARAMS* pdispparams,
                                      VARIANT* pvarResult,
                                      int timeout_ms) {
    if (dispid <= 0 || static_cast<size_t>(dispid) > impl_->dispid_names.size()) {
        return DISP_E_MEMBERNOTFOUND;
    }
    const std::string& utf8 = impl_->dispid_names[static_cast<size_t>(dispid - 1)];
    return InvokeByNameCom(Utf8ToWide(utf8), pdispparams, pvarResult, timeout_ms);
}

#endif  // _WIN32

std::string GetConfiguredScriptEngineMode() {
    const char* env = std::getenv("VWORLDS_SCRIPT_ENGINE");
    if (!env || !*env) return "auto";
    return ToLowerAscii(std::string(env));
}

}  // namespace vwscript
