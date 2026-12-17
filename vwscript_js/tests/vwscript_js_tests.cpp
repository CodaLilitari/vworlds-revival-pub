#include "vwscript_js/qjs_runtime.h"
#include "vwscript_js/vbs_to_js.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

int g_passed = 0;
int g_failed = 0;

void Check(bool cond, const std::string& label, const std::string& detail = "") {
    if (cond) {
        ++g_passed;
    } else {
        ++g_failed;
        std::cerr << "FAIL: " << label;
        if (!detail.empty()) std::cerr << " -- " << detail;
        std::cerr << "\n";
    }
}

std::string ReadFile(const fs::path& p) {
    std::ifstream ifs(p, std::ios::binary);
    std::ostringstream oss;
    oss << ifs.rdbuf();
    return oss.str();
}

void TestTranspilerAndRuntimeFeatures() {
    vwscript::QjsRuntime rt;
    Check(rt.Initialize(), "QjsRuntime::Initialize");

    // 1. Subroutines, Functions, implicit return, recursion, Exit Function/Sub, case-insensitivity
    const char* vbs_core = R"VBS(
Option Explicit
Rem Top-level REM comment
Const BASE_VAL = 10
Dim gTotal

Function AddAndDouble(a, b)
    Dim s
    s = a + b
    If s < 0 Then
        AddAndDouble = 0
        Exit Function
    End If
    addanddouble = s * 2
End Function

Function Fact(n)
    If n <= 1 Then Fact = 1 : Exit Function
    Fact = n * Fact(n - 1)
End Function

Sub Accumulate(n)
    Dim i
    gTotal = 0
    For i = 1 To n
        If i = 4 Then Exit For
        gTotal = gTotal + i
    Next
End Sub

Function CountDownSum(startVal)
    Dim i, acc
    acc = 0
    For i = startVal To 1 Step -2
        acc = acc + i
    Next i
    CountDownSum = acc
End Function

Function SelectClassify(v)
    Dim out
    Select Case v
        Case 1, 2
            out = "small"
        Case "alpha", "beta"
            out = "greek"
        Case Else
            out = "other"
    End Select
    SelectClassify = out
End Function

Function ExitForInsideSelect()
    Dim i, found
    found = -1
    For i = 0 To 10
        Select Case i
            Case 5
                found = i
                Exit For
        End Select
    Next
    ExitForInsideSelect = found
End Function

Function LoopsTest()
    Dim a, b, c, d
    a = 0
    Do While a < 5
        a = a + 1
    Loop
    b = 0
    Do Until b = 3
        b = b + 1
    Loop
    c = 0
    Do
        c = c + 1
        If c = 4 Then Exit Do
    Loop While c < 10
    d = 0
    While d < 2
        d = d + 1
    Wend
    LoopsTest = a * 1000 + b * 100 + c * 10 + d
End Function

Function OperatorsAndLogic()
    Dim x, arr(3), s
    x = Nothing
    Dim ok1, ok2, ok3, ok4
    ok1 = Not x Is Nothing
    ok2 = (x Is Nothing) And (5 <> 4) And (10 Mod 3 = 1) And (7 \ 2 = 3)
    ok3 = (True Xor False) And (Not False) And (2 ^ 3 = 8)
    s = "Hello" & " " & "VWorlds"
    arr(0) = 11
    arr(1) = 22
    ReDim Preserve arr(4)
    arr(4) = 55
    ok4 = (arr(0) = 11) And (arr(4) = 55) And (UBound(arr) = 4) And (LBound(arr) = 0)
    OperatorsAndLogic = CStr(Not ok1) & "|" & CStr(ok2) & "|" & CStr(ok3) & "|" & CStr(ok4) & "|" & s
End Function

Function BuiltinsTest()
    Dim parts, joined, r
    parts = Split("red,green,blue", ",")
    joined = Join(parts, "-")
    r = CStr(Len("abcdef")) & "|" & _
        Left("abcdef", 3) & "|" & _
        Right("abcdef", 2) & "|" & _
        Mid("abcdef", 2, 3) & "|" & _
        CStr(InStr("hello world", "world")) & "|" & _
        UCase("ab") & "|" & _
        LCase("XY") & "|" & _
        Trim("  hi  ") & "|" & _
        LTrim("  a") & "|" & _
        RTrim("b  ") & "|" & _
        Replace("a-b-a", "a", "z") & "|" & _
        joined & "|" & _
        CStr(CInt("42")) & "|" & _
        CStr(CLng(100)) & "|" & _
        CStr(CDbl("2.5")) & "|" & _
        CStr(CBool(1)) & "|" & _
        CStr(IsEmpty(Empty)) & "|" & _
        CStr(IsNull(Null)) & "|" & _
        CStr(IsObject(Nothing)) & "|" & _
        CStr(IsNumeric("123.4")) & "|" & _
        CStr(Int(-1.2)) & "|" & _
        CStr(Fix(-1.2)) & "|" & _
        CStr(Abs(-9)) & "|" & _
        CStr(Sqr(16)) & "|" & _
        Chr(65) & "|" & _
        CStr(Asc("A")) & "|" & _
        TypeName("hi")
    BuiltinsTest = r
End Function

Function MathAndTimeTest()
    Dim v
    Randomize 42
    v = Rnd
    MathAndTimeTest = (Abs(Sin(0)) < 0.001) And (Abs(Cos(0) - 1) < 0.001) And (Abs(Tan(0)) < 0.001) And (v >= 0) And (v < 1) And (Timer >= 0) And (Not IsEmpty(Now))
End Function

Function ForEachAndArrayTest()
    Dim items, it, sum
    items = Array(2, 4, 6, 8)
    sum = 0
    For Each it In items
        sum = sum + it
    Next
    ForEachAndArrayTest = sum
End Function
)VBS";

    bool loaded = rt.LoadCode(vbs_core, vwscript::ScriptLanguage::VBScript, "core_test.vbs");
    Check(loaded, "Load core VBScript test suite", rt.GetLastError().message);

    std::string res;
    Check(rt.CallFunctionJson("AddAndDouble", {"3", "4"}, &res) && res == "14", "AddAndDouble(3,4)==14", res);
    Check(rt.CallFunctionJson("addanddouble", {"-5", "1"}, &res) && res == "0", "AddAndDouble negative Exit Function", res);
    Check(rt.CallFunctionJson("FACT", {"5"}, &res) && res == "120", "Recursive Fact(5)==120", res);
    Check(rt.CallFunctionJson("Accumulate", {"10"}, &res), "Accumulate(10)");
    Check(rt.EvalToString("gTotal", vwscript::ScriptLanguage::VBScript, &res) && res == "6", "gTotal==6 after Exit For", res);
    Check(rt.CallFunctionJson("CountDownSum", {"7"}, &res) && res == "16", "For Step -2 sum (7+5+3+1)==16", res);
    Check(rt.CallFunctionJson("SelectClassify", {"2"}, &res) && res == "\"small\"", "Select Case multi-value int", res);
    Check(rt.CallFunctionJson("SelectClassify", {"\"beta\""}, &res) && res == "\"greek\"", "Select Case string", res);
    Check(rt.CallFunctionJson("SelectClassify", {"99"}, &res) && res == "\"other\"", "Select Case Else", res);
    Check(rt.CallFunctionJson("ExitForInsideSelect", {}, &res) && res == "5", "Exit For inside Select Case", res);
    Check(rt.CallFunctionJson("LoopsTest", {}, &res) && res == "5342", "Do While/Until/Loop While/While Wend", res);
    Check(rt.CallFunctionJson("OperatorsAndLogic", {}, &res) &&
              res == "\"True|True|True|True|Hello VWorlds\"",
          "Operators, Not Is Nothing, Mod, \\, ^, ReDim Preserve", res);
    Check(rt.CallFunctionJson("BuiltinsTest", {}, &res) &&
              res == "\"6|abc|ef|bcd|7|AB|xy|hi|a|b|z-b-z|red-green-blue|42|100|2.5|True|True|True|False|True|-2|-1|9|4|A|65|String\"",
          "All VBScript builtins", res);
    Check(rt.CallFunctionJson("MathAndTimeTest", {}, &res) && res == "true", "Trig, Rnd, Timer, Now", res);
    Check(rt.CallFunctionJson("ForEachAndArrayTest", {}, &res) && res == "20", "For Each + Array()", res);
}

void TestDirectivesAndReservedIdent() {
    const char* vbs = R"VBS(
$ENGINE={B54F3741-5B07-11cf-A4B0-00AA004A55E8}
$INCLUDE="helper.vbs"
#include "extra.vbs"
Sub Touch(This, val)
    This.Name = val
End Sub
)VBS";
    auto tr = vwscript::TranspileVBScriptToJS(vbs);
    Check(tr.ok, "Directives + `This` param transpile", tr.error_message);
    Check(tr.detected_engine == "{B54F3741-5B07-11cf-A4B0-00AA004A55E8}", "Detected $ENGINE", tr.detected_engine);
    Check(tr.includes.size() == 2 && tr.includes[0] == "helper.vbs" && tr.includes[1] == "extra.vbs",
          "Parsed $INCLUDE and #include");
}

void TestWatchdogTimeout() {
    vwscript::QjsRuntime rt;
    Check(rt.Initialize(), "Watchdog runtime init");
    rt.SetDefaultTimeoutMs(150);

    const char* infinite_vbs = R"VBS(
Sub SpinForever()
    Do While True
    Loop
End Sub
)VBS";
    Check(rt.LoadCode(infinite_vbs, vwscript::ScriptLanguage::VBScript, "spin.vbs"), "Load SpinForever");

    auto t0 = std::chrono::steady_clock::now();
    bool ok = rt.CallFunctionJson("SpinForever", {}, nullptr, 150);
    auto elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                          std::chrono::steady_clock::now() - t0)
                          .count();

    Check(!ok, "SpinForever must fail due to watchdog timeout");
    Check(rt.GetLastError().timed_out, "Watchdog sets timed_out=true", rt.GetLastError().message);
    Check(elapsed_ms < 1500, "Watchdog interrupts promptly (<1500ms)", std::to_string(elapsed_ms) + "ms");
}

void TestMockWorldExecution() {
    vwscript::QjsRuntime rt;
    Check(rt.Initialize(), "Mock World runtime init");

    // Set up rich mock World/Self/IThing objects matching VWorlds COM API
    const char* mock_setup_js = R"JS(
        globalThis.__log = [];
        const makeThing = (name) => ({
            Name: name,
            Description: "",
            Position: { X: 0, Y: 0, Z: 0 },
            Direction: { X: 0, Y: 0, Z: 1 },
            _props: {},
            Say(msg) { globalThis.__log.push(this.Name + " says: " + msg); },
            Tell(msg) { globalThis.__log.push("tell(" + this.Name + "): " + msg); },
            MoveInto(dest) { this.Container = dest; dest._items.push(this); },
            property(k) { return this._props[k]; },
            set_property(k, v) { this._props[k] = v; },
        });
        const room = { Name: "MainRoom", _items: [] };
        room.Contents = {
            get Count() { return room._items.length; },
            Property(i) { return room._items[i]; },
            Thing(i) { return room._items[i]; },
        };
        const alice = makeThing("Alice");
        const lamp = makeThing("BrassLamp");
        alice.MoveInto(room);
        lamp.MoveInto(room);
        const worldObj = {
            Version: "1.50.281-qjs",
            User: alice,
            _traceLevels: {},
            set_TraceLevel(cat, lvl) { this._traceLevels[cat] = lvl; },
            Trace(msg) { globalThis.__log.push("TRACE: " + msg); },
            FireUIEvent(who, evt, arg) { globalThis.__log.push("UI:" + evt + ":" + who.Name + ":" + arg); },
            CreateVector(x, y, z) { return { X: x, Y: y, Z: z }; },
        };
        globalThis.World = worldObj;
        globalThis.world = worldObj;
        globalThis.Self = lamp;
        globalThis.self = lamp;
    )JS";
    Check(rt.LoadCode(mock_setup_js, vwscript::ScriptLanguage::JavaScript, "mock_world.js"),
          "Install mock World/Self/IThing", rt.GetLastError().message);

    // Run VWorlds-style in-world VBScript interacting with World, This, For Each, indexed properties
    const char* inworld_vbs = R"VBS(
Option Explicit

Sub OnUse(This, User)
    Dim item, names
    World.TraceLevel("*") = 4
    This.property("lastUser") = User.Name
    names = ""
    For Each item In User.Container.Contents
        If Len(names) > 0 Then names = names & ","
        names = names & item.Name
    Next
    User.Say "Used " & This.Name & " with " & names
    World.FireUIEvent User, "ItemUsed", This.Name
End Sub
)VBS";
    Check(rt.LoadCode(inworld_vbs, vwscript::ScriptLanguage::VBScript, "lamp_module.vbs"),
          "Load in-world VBScript handler", rt.GetLastError().message);

    std::string out;
    Check(rt.EvalToString("onuse(Self, World.User); JSON.stringify(globalThis.__log)",
                          vwscript::ScriptLanguage::JavaScript, &out),
          "Invoke OnUse(Self, World.User)", rt.GetLastError().message);
    Check(out.find("Alice says: Used BrassLamp with Alice,BrassLamp") != std::string::npos,
          "Mock IThing.Say output matches", out);
    Check(out.find("UI:ItemUsed:Alice:BrassLamp") != std::string::npos,
          "Mock World.FireUIEvent output matches", out);

    std::string trace_lvl;
    Check(rt.EvalToString("String(World._traceLevels['*'])", vwscript::ScriptLanguage::JavaScript, &trace_lvl) &&
              trace_lvl == "4",
          "Indexed property setter World.TraceLevel('*') = 4", trace_lvl);
    std::string last_user;
    Check(rt.EvalToString("Self.property('lastUser')", vwscript::ScriptLanguage::JavaScript, &last_user) &&
              last_user == "Alice",
          "Indexed property setter This.property('lastUser') = User.Name", last_user);

    // Native JavaScript module/inline method execution
    const char* native_js = R"JS(
        function jsGreet(target) {
            return "Hello from QuickJS, " + target.Name + " (" + World.Version + ")";
        }
    )JS";
    Check(rt.LoadCode(native_js, vwscript::ScriptLanguage::JavaScript, "native.js"),
          "Load native JavaScript module", rt.GetLastError().message);
    std::string js_out;
    Check(rt.EvalToString("jsGreet(World.User)", vwscript::ScriptLanguage::JavaScript, &js_out) &&
              js_out == "Hello from QuickJS, Alice (1.50.281-qjs)",
          "Execute native JavaScript against World", js_out);
}

void TestAll35InWorldCorpus(const fs::path& content_root) {
    // Exact 35 in-world files documented in docs/ui-host-vbscript-plan.md §2.1
    std::vector<fs::path> files;
    auto collect = [&](const fs::path& dir, const std::string& ext, bool recursive = false) {
        if (!fs::exists(dir)) return;
        if (recursive) {
            for (const auto& entry : fs::recursive_directory_iterator(dir)) {
                if (entry.is_regular_file() && entry.path().extension() == ext) {
                    files.push_back(entry.path());
                }
            }
        } else {
            for (const auto& entry : fs::directory_iterator(dir)) {
                if (entry.is_regular_file() && entry.path().extension() == ext) {
                    files.push_back(entry.path());
                }
            }
        }
    };

    collect(content_root / "Worlds" / "DesktopWorld" / "vbmodules", ".vbs");
    collect(content_root / "SDK" / "Library" / "vbmodules", ".vbs");
    collect(content_root / "SDK" / "wizards" / "world" / "Kits", ".scr");
    collect(content_root / "Client" / "Exemplar", ".vbs", true);
    collect(content_root / "Worlds", ".scr");
    collect(content_root / "Worlds" / "Chess", ".vbs");

    std::sort(files.begin(), files.end());
    files.erase(std::unique(files.begin(), files.end()), files.end());

    std::cout << "Corpus: found " << files.size() << " in-world VBScript/.scr files under "
              << content_root.string() << "\n";
    Check(files.size() == 35, "Expected exactly 35 in-world VBS/SCR files",
          "found " + std::to_string(files.size()));

    vwscript::QjsRuntime compiler_rt;
    Check(compiler_rt.Initialize(), "Corpus QuickJS compiler init");

    int transpiled_ok = 0;
    int compiled_ok = 0;
    for (const auto& p : files) {
        std::string src = ReadFile(p);
        vwscript::TranspileOptions opts;
        opts.filename = p.string();
        auto tr = vwscript::TranspileVBScriptToJS(src, opts);
        if (!tr.ok) {
            Check(false, "Transpile " + p.string(),
                  "line " + std::to_string(tr.error_line) + ":" + std::to_string(tr.error_col) +
                      " " + tr.error_message);
            continue;
        }
        ++transpiled_ok;

        if (!compiler_rt.CompileCheckJS(tr.js_code, p.string())) {
            Check(false, "QuickJS compile " + p.string(), compiler_rt.GetLastError().message);
            continue;
        }
        ++compiled_ok;
    }

    std::cout << "Corpus result: " << transpiled_ok << "/" << files.size()
              << " transpiled, " << compiled_ok << "/" << files.size()
              << " compiled in QuickJS-ng.\n";
    Check(transpiled_ok == 35 && compiled_ok == 35, "All 35 in-world files transpile + compile cleanly");

    // Execute real shipped in-world scripts end-to-end against mock VWorlds objects!
    // 1. content/Worlds/Chess/ChessModule.vbs
    {
        vwscript::QjsRuntime rt;
        rt.Initialize();
        rt.LoadCode(
            "globalThis.__events = [];"
            "globalThis.World = globalThis.world = {"
            "  FireUIEvent(who, name, arg) { globalThis.__events.push([who.Name, name, arg]); }"
            "};"
            "globalThis._vbs_this = { Name: 'Knight', Mover: 'White', PositionXY: 'e4' };",
            vwscript::ScriptLanguage::JavaScript, "chess_mock.js");
        fs::path chess = content_root / "Worlds" / "Chess" / "ChessModule.vbs";
        Check(rt.LoadFile(chess.string(), vwscript::ScriptLanguage::VBScript),
              "Execute load ChessModule.vbs", rt.GetLastError().message);
        Check(rt.CallFunctionJson("FirePieceMoved", {"\"move\"", "\"\""}),
              "Execute ChessModule.vbs::FirePieceMoved", rt.GetLastError().message);
        std::string res;
        Check(rt.EvalToString("JSON.stringify(globalThis.__events)",
                              vwscript::ScriptLanguage::JavaScript, &res) &&
                  res.find("PieceMoved") != std::string::npos && res.find("e4") != std::string::npos,
              "ChessModule.vbs fired PieceMoved event with Mover/PositionXY", res);
    }

    // 2. content/Worlds/DesktopWorld/vbmodules/music_module.vbs -> room_initAnimations
    {
        vwscript::QjsRuntime rt;
        rt.Initialize();
        fs::path music = content_root / "Worlds" / "DesktopWorld" / "vbmodules" / "music_module.vbs";
        Check(rt.LoadFile(music.string(), vwscript::ScriptLanguage::VBScript),
              "Load music_module.vbs", rt.GetLastError().message);
        Check(rt.CallFunctionJson("room_initAnimations", {}),
              "Execute music_module.vbs::room_initAnimations", rt.GetLastError().message);
        std::string res;
        Check(rt.EvalToString("String(animstatus[50]) + ':' + String(animtimers[0])",
                              vwscript::ScriptLanguage::JavaScript, &res) &&
                  res == "0:null",
              "music_module.vbs initialized 51 animation slots", res);
    }

    // 3. content/Worlds/vwcore.scr -> CreateWorld
    {
        vwscript::QjsRuntime rt;
        rt.Initialize();
        rt.LoadCode(
            "globalThis.__traces = [];"
            "const mockWorld = {"
            "  Version: '1.50.281',"
            "  EnableRoamingProfiles: true,"
            "  _tl: {},"
            "  set_TraceLevel(c, v) { this._tl[c] = v; },"
            "  Trace(m) { globalThis.__traces.push(m); }"
            "};"
            "globalThis.XObject = globalThis.xobject = {"
            "  ConnectLocal(fn) { mockWorld._file = fn; return mockWorld; },"
            "  Connect(url) { mockWorld._url = url; return mockWorld; }"
            "};",
            vwscript::ScriptLanguage::JavaScript, "vwcore_mock.js");
        fs::path vwcore = content_root / "Worlds" / "vwcore.scr";
        Check(rt.LoadFile(vwcore.string(), vwscript::ScriptLanguage::VBScript),
              "Load vwcore.scr", rt.GetLastError().message);
        Check(rt.CallFunctionJson("CreateWorld", {"\"DemoWorld\""}),
              "Execute vwcore.scr::CreateWorld", rt.GetLastError().message);
        std::string traces;
        Check(rt.EvalToString("JSON.stringify(globalThis.__traces)",
                              vwscript::ScriptLanguage::JavaScript, &traces) &&
                  traces.find("Done with CreateWorld") != std::string::npos,
              "vwcore.scr::CreateWorld traced completion", traces);
    }

    // 4. Dynamic VBScript `this` / `super` -> World.This / World.Super
    {
        vwscript::QjsRuntime rt;
        rt.Initialize();
        rt.LoadCode(
            "globalThis.World = globalThis.world = {"
            "  This: { Name: 'QJSRoom', Description: '' },"
            "  Super: { Name: 'Room_Exemplar' }"
            "};",
            vwscript::ScriptLanguage::JavaScript, "this_mock.js");
        const std::string vbs =
            "Function VbsThisTest(x)\n"
            "  this.Description = \"Set:\" & CStr(x)\n"
            "  VbsThisTest = this.Name & \"|\" & super.Name & \"|\" & this.Description\n"
            "End Function\n";
        Check(rt.LoadCode(vbs, vwscript::ScriptLanguage::VBScript, "this_test.vbs"),
              "Load VBScript using unqualified this/super", rt.GetLastError().message);
        std::string out;
        Check(rt.CallFunctionJson("VbsThisTest", {"42"}, &out) &&
                  out == "\"QJSRoom|Room_Exemplar|Set:42\"",
              "VBScript this/super resolves dynamically to World.This / World.Super", out);

        Check(rt.LoadCode("function JsThisTest(a, b) { return 'JS:' + (a + b) + ':' + this.Name; }",
                          vwscript::ScriptLanguage::JavaScript, "this_js.js"),
              "Load native JS using `this`", rt.GetLastError().message);
        std::string js_out;
        Check(rt.CallFunctionJson("JsThisTest", {"19", "23"}, &js_out) &&
                  js_out == "\"JS:42:QJSRoom\"",
              "Native JS `this` binds to World.This", js_out);
    }
}

void TestStarlightObservatoryScript(const fs::path& repo_root) {
    fs::path script_path = repo_root / "scripts" / "starlight_observatory.js";
    if (!fs::exists(script_path)) {
        Check(false, "scripts/starlight_observatory.js exists", script_path.string());
        return;
    }

    vwscript::QjsRuntime rt;
    Check(rt.Initialize(), "StarlightObservatory QjsRuntime::Initialize");

    const char* mock_world = R"JS(
        const _things = {
            CelestialCore: { Name: "CelestialCore", Description: "Initial core" },
            BeaconOrb: { Name: "BeaconOrb", Description: "Initial beacon", BeaconLit: false }
        };
        const _rotunda = { Name: "StarlightRotunda", AstrolabeReadings: 0, TourCount: 0 };
        globalThis.World = globalThis.world = {
            This: _rotunda,
            Super: { Name: "Room_Exemplar" },
            Find: function(name) { return _things[name] || null; },
            _things: _things
        };
    )JS";
    Check(rt.LoadCode(mock_world, vwscript::ScriptLanguage::JavaScript, "starlight_mock.js"),
          "Load StarlightObservatory mock World", rt.GetLastError().message);

    std::string src = ReadFile(script_path);
    Check(!src.empty(), "Read scripts/starlight_observatory.js");
    Check(rt.LoadCode(src, vwscript::ScriptLanguage::JavaScript, "starlight_observatory.js"),
          "Load scripts/starlight_observatory.js on QuickJS-ng", rt.GetLastError().message);

    std::string out;
    Check(rt.CallFunctionJson("InspectAstrolabe", {"\"Stargazer\""}, &out) &&
              out.find("Reading #1 for Stargazer") != std::string::npos &&
              out.find("azimuth 37 deg") != std::string::npos,
          "InspectAstrolabe #1 aligns armillary and increments counter", out);

    Check(rt.CallFunctionJson("InspectAstrolabe", {"\"Vespera\""}, &out) &&
              out.find("Reading #2 for Vespera") != std::string::npos &&
              out.find("azimuth 74 deg") != std::string::npos,
          "InspectAstrolabe #2 advances alignment", out);

    Check(rt.EvalToString("World._things.CelestialCore.Description", vwscript::ScriptLanguage::JavaScript, &out) &&
              out.find("Reading #2 for Vespera") != std::string::npos,
          "InspectAstrolabe updates CelestialCore.Description via World.Find", out);

    Check(rt.CallFunctionJson("ToggleStarlightBeacon", {"\"Vespera\""}, &out) &&
              out.find("BEACON_ON|Vespera|Ignited") != std::string::npos,
          "ToggleStarlightBeacon ignites BeaconOrb", out);

    Check(rt.CallFunctionJson("ToggleStarlightBeacon", {"\"Stargazer\""}, &out) &&
              out.find("BEACON_OFF|Stargazer|Resting") != std::string::npos,
          "ToggleStarlightBeacon rests BeaconOrb on second toggle", out);

    std::string f1, f2;
    Check(rt.CallFunctionJson("ConstellationFortune", {"\"Andrei\""}, &f1) &&
              rt.CallFunctionJson("ConstellationFortune", {"\"Andrei\""}, &f2) &&
              f1 == f2 && f1.find(':') != std::string::npos,
          "ConstellationFortune returns deterministic constellation reading", f1);

    Check(rt.CallFunctionJson("GuidedTourStep", {"0", "\"Stargazer\""}, &out) &&
              out.find("\"room\":\"StarlightRotunda\"") != std::string::npos &&
              out.find("\"landmark\":\"AstrolabePedestal\"") != std::string::npos,
          "GuidedTourStep(0) starts at AstrolabePedestal in StarlightRotunda", out);

    Check(rt.CallFunctionJson("GuidedTourStep", {"2", "\"Stargazer\""}, &out) &&
              out.find("\"portal\":\"NorthPortal\"") != std::string::npos,
          "GuidedTourStep(2) crosses NorthPortal", out);

    Check(rt.CallFunctionJson("GuidedTourStep", {"3", "\"Stargazer\""}, &out) &&
              out.find("\"room\":\"StarlightTerrace\"") != std::string::npos &&
              out.find("\"landmark\":\"BeaconOrb\"") != std::string::npos,
          "GuidedTourStep(3) visits BeaconOrb on StarlightTerrace", out);

    Check(rt.EvalToString("String(World.This.TourCount)", vwscript::ScriptLanguage::JavaScript, &out) && out == "1",
          "GuidedTourStep increments World.This.TourCount on step 0", out);
}

}  // namespace

int main(int argc, char** argv) {
    fs::path content_root = (argc >= 2) ? fs::path(argv[1]) : fs::path("content");

    TestTranspilerAndRuntimeFeatures();
    TestDirectivesAndReservedIdent();
    TestWatchdogTimeout();
    TestMockWorldExecution();

    if (fs::exists(content_root)) {
        TestAll35InWorldCorpus(content_root);
        TestStarlightObservatoryScript(fs::absolute(content_root).parent_path());
    } else {
        std::cerr << "WARNING: content dir not found at " << content_root.string()
                  << " (pass path as argv[1])\n";
        ++g_failed;
    }

    std::cout << "\nvwscript_js_tests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return g_failed == 0 ? 0 : 1;
}
