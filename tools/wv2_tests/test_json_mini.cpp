#include "../../webclient-wv2/json_mini.h"

#include <cassert>
#include <iostream>
#include <string>

int main() {
    // 1. Parse viewportRect message
    wv2json::Value v;
    assert(wv2json::Parse(R"({"type":"viewportRect","x":12,"y":42,"width":1024,"height":768,"visible":true})", &v));
    assert(v.IsObject());
    assert(v.Get("type").AsString() == "viewportRect");
    assert(v.Get("x").AsInt() == 12);
    assert(v.Get("width").AsInt() == 1024);
    assert(v.Get("visible").AsBool() == true);

    // 2. Round-trip RPC response with nested arrays, escapes, unicode
    wv2json::Value resp = wv2json::Value::MakeObject();
    resp.Set("type", "event");
    resp.Set("event", "OnUIEvent");
    wv2json::Value data = wv2json::Value::MakeObject();
    data.Set("fromId", 42);
    data.Set("fromName", "Vespera");
    wv2json::Value args = wv2json::Value::MakeArray();
    args.Push("Line 1\nLine \"2\" \\ end");
    args.Push(3.5);
    args.Push(nullptr);
    data.Set("args", args);
    resp.Set("data", data);

    std::string dumped = resp.Dump();
    wv2json::Value reparsed;
    assert(wv2json::Parse(dumped, &reparsed));
    assert(reparsed.Get("data").Get("fromId").AsInt() == 42);
    assert(reparsed.Get("data").Get("fromName").AsString() == "Vespera");
    assert(reparsed.Get("data").Get("args").AsArray()[0].AsString() == "Line 1\nLine \"2\" \\ end");
    assert(reparsed.Get("data").Get("args").AsArray()[1].AsNumber() == 3.5);
    assert(reparsed.Get("data").Get("args").AsArray()[2].IsNull());

    // 3. Reject malformed JSON
    wv2json::Value bad;
    assert(!wv2json::Parse("{unterminated", &bad));
    assert(!wv2json::Parse("[1, 2, ]", &bad));

    std::cout << "test_json_mini: ALL PASSED\n";
    return 0;
}
