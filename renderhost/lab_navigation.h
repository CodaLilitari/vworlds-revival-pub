// Both local views navigate Visitor's current 3D frame and use the regular
// multimedia module to publish its position and orientation.
#pragma once

class LabNavigation {
public:
    enum Command : UINT {
        Left = 120, Forward, Back, Right, Home, Portal, Send
    };
    static constexpr int BarHeight = 36;
    static constexpr int InputHeight = 29;

    bool Create(CWnd* owner) {
        if (!m_font.CreateFont(-15, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                CLEARTYPE_QUALITY, DEFAULT_PITCH, "Segoe UI")) return false;
        CRect rect(0, 0, 1, 1);
        const DWORD visible = WS_CHILD | WS_VISIBLE;
        if (!m_label.Create("Connecting...", visible | SS_CENTERIMAGE | SS_CENTER,
                            rect, owner, 119)) return false;
        m_label.SetFont(&m_font);
        const char* names[] = {"Turn left", "Forward", "Back", "Turn right",
                               "Center", "Portal   F6", "Send"};
        for (UINT id = Left; id <= Send; ++id) {
            CButton& b = m_buttons[id - Left];
            if (!b.Create(names[id - Left], visible | WS_TABSTOP | BS_PUSHBUTTON,
                          rect, owner, id)) return false;
            b.SetFont(&m_font);
        }
        return true;
    }

    void Layout(CTextBox& history, CTextBox& input, int width, int top, int height) {
        if (!m_buttons[Send - Left].GetSafeHwnd()) return;
        const int dest = 144;
        const int size = min(90, max(60, (width - dest - 100) / 5));
        const int start = width - dest - 5 * size;
        m_label.MoveWindow(0, top, start, BarHeight);
        for (UINT id = Left; id < Portal; ++id)
            m_buttons[id - Left].MoveWindow(start + size * (id - Left), top + 3,
                                           size - 2, BarHeight - 6);
        m_buttons[Portal - Left].MoveWindow(width - dest, top + 3, dest - 3, BarHeight - 6);
        history.MoveWindow(0, top + BarHeight, width, height - top - BarHeight - InputHeight);
        input.MoveWindow(0, height - InputHeight + 2, width - 78, InputHeight - 3);
        m_buttons[Send - Left].MoveWindow(width - 76, height - InputHeight + 1, 74, InputHeight - 2);
    }

    void Refresh(IWorld* world) {
        if (!world || !m_label.GetSafeHwnd()) return;
        CComPtr<IThing> user, room;
        CString name;
        if (!GetRoom(world, user, room, name)) return;
        if (name != m_room) {
            m_room = name;
            m_buttons[Portal - Left].SetWindowText(name == "Lobby" ?
                "Enter Gallery    F6" : "Enter Lobby    F6");
            m_buttons[Portal - Left].EnableWindow(TRUE);
            m_wait = 0;
        }
        if (m_wait > 0 && --m_wait == 0)
            m_buttons[Portal - Left].EnableWindow(TRUE);
        CString label = name;
        CComPtr<IVector> pos;
        float x, y, z;
        CRect area;
        m_label.GetClientRect(&area);
        if (area.Width() >= 172 &&
            Vector(user, L"Position", pos, x, y, z))
            label.Format("%s    X %.1f   Z %.1f", (LPCSTR)name, x, z);
        if (m_status != label) {
            m_status = label;
            m_label.SetWindowText(label);
        }
    }

    bool Move(IWorld* world, UINT command) {
        if (!world || m_wait) return false;
        CComPtr<IThing> user, room;
        CString name;
        if (!GetRoom(world, user, room, name)) return false;
        if (command == Portal) {
            CComPtr<IThing> door;
            CComVariant quiet(true), result;
            CComBSTR key(name == "Lobby" ? L"ToGallery" : L"ToLobby");
            if (FAILED(room->FindWithin(key, quiet, &door)) || !door) return false;
            CComVariant visitor(static_cast<IDispatch*>(user.p));
            if (FAILED(door->InvokeMethod(CComBSTR(L"Transport"), visitor, &result))) return false;
            m_wait = 20;
            m_buttons[Portal - Left].EnableWindow(FALSE);
            return true;
        }
        // The native navigator owns this transform. Updating just the world
        // vectors leaves the camera behind and its next one-second heartbeat
        // overwrites those vectors. Fetch a fresh frame after each room change.
        CComVariant value;
        if (FAILED(user->InvokeMethodExt(CComBSTR("GetFrame"), nullptr, &value)) ||
            value.vt != VT_DISPATCH || !value.pdispVal) return false;
        CComQIPtr<IVWFrame> frame(value.pdispVal);
        CComPtr<IVWFrame> parent;
        float x, y, z, dx, dy, dz, ux, uy, uz;
        if (!frame || FAILED(frame->GetParent(&parent)) || !parent ||
            FAILED(frame->GetPositionEx(parent, &x, &y, &z)) ||
            FAILED(frame->GetOrientationEx(parent, &dx, &dy, &dz, &ux, &uy, &uz))) return false;
        if (command == Home) {
            if (FAILED(frame->SetPositionEx(parent, 0.f, y, 0.f)) ||
                FAILED(frame->SetOrientationEx(parent, 0.f, 0.f, 1.f, 0.f, 1.f, 0.f))) return false;
        } else {
            const float length = sqrtf(dx * dx + dz * dz);
            if (!(length > 0.0001f)) return false;
            dx /= length;
            dz /= length;
            if (command == Left || command == Right) {
                const float angle = command == Right ? 0.26179939f : -0.26179939f;
                if (FAILED(frame->SetOrientationEx(parent, dx * cosf(angle) + dz * sinf(angle), 0.f,
                                                  dz * cosf(angle) - dx * sinf(angle), ux, uy, uz)))
                    return false;
            } else {
                const float step = command == Forward ? .5f : -.5f;
                if (FAILED(frame->SetPositionEx(parent, Bound(x + dx * step), y, Bound(z + dz * step))))
                    return false;
            }
        }
        // Publish this step immediately. The regular periodic update remains
        // enabled for native keyboard or mouse navigation between commands.
        CComVariant visitor(static_cast<IDispatch*>(user.p)), result;
        return SUCCEEDED(user->InvokeMethod(CComBSTR("PositionOrientationHeartbeat"), visitor, &result));
    }

private:
    static float Bound(float n) { return n < -8.f ? -8.f : n > 8.f ? 8.f : n; }
    static bool GetRoom(IWorld* world, CComPtr<IThing>& user,
                        CComPtr<IThing>& room, CString& name) {
        CComBSTR value;
        if (FAILED(world->get_User(&user)) || !user ||
            FAILED(user->get_Container(&room)) || !room ||
            FAILED(room->get_Name(&value)) || !value.m_str) return false;
        name = CString(value.m_str);
        return name == "Lobby" || name == "Gallery";
    }
    static bool Vector(IThing* user, LPCOLESTR key, CComPtr<IVector>& vec,
                       float& x, float& y, float& z) {
        CComPtr<IObjectProperty> raw;
        return SUCCEEDED(user->get_ObjectProperty(CComBSTR(key), &raw)) && raw &&
            SUCCEEDED(raw->QueryInterface(__uuidof(IVector), (void**)&vec)) && vec &&
            SUCCEEDED(vec->get(&x, &y, &z));
    }
    CFont m_font;
    CStatic m_label;
    CButton m_buttons[Send - Left + 1];
    CString m_status, m_room;
    int m_wait = 0;
};
