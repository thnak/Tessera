# SPDX-License-Identifier: MIT
"""lldb pretty-printers for the Tessera runtime types a developer inspects (issue #1843).

The installed copy lives under `<prefix>/lib/debug/tessera_lldb.py`. Load it in lldb:

    (lldb) command script import <prefix>/lib/debug/tessera_lldb.py

or from your ~/.lldbinit:

    command script import <prefix>/lib/debug/tessera_lldb.py

Collect the same types as the gdb script (`tools/debug/tessera-gdb.py`): `ui::Node`,
`ui::style::ComputedValue`, `ColorRgba`, `appfw::Observable<T>`, `ui::StringMap<V>`,
`ui::style::InlineList<T, N>`, `stage::Handle`, the runtime id structs, the image types and
`std::string`/`std::string_view`/`std::vector`. Nothing here calls into the inferior or holds a
lock; fields are read by name and a missing layout falls back to lldb's default rendering.
"""

import struct

import lldb

MAX_ITEMS = 8
MAX_STRING_BYTES = 120
MAX_READ_BYTES = 4096

ELEMENT_KINDS = {
    1: "View", 2: "Text", 3: "Button", 4: "TextInput", 5: "TextArea", 6: "Image", 7: "Path",
    8: "Scroll", 9: "Spacer", 10: "VirtualList", 11: "VirtualGrid", 12: "ErrorBoundary",
    13: "Suspense", 14: "CustomElement", 15: "Component", 16: "Slot", 17: "VirtualItem",
    18: "Canvas",
}

UNIT_SUFFIXES = {
    "Px": "px", "Deg": "deg", "Seconds": "s", "Millis": "ms", "Em": "em", "Rem": "rem",
    "Pt": "pt", "Cqw": "cqw", "Cqh": "cqh", "Cqi": "cqi", "Cqb": "cqb", "Cqmin": "cqmin",
    "Cqmax": "cqmax", "Vw": "vw", "Vh": "vh", "Vmin": "vmin", "Vmax": "vmax", "Svw": "svw",
    "Svh": "svh", "Svmin": "svmin", "Svmax": "svmax", "Lvw": "lvw", "Lvh": "lvh",
    "Lvmin": "lvmin", "Lvmax": "lvmax", "Dvw": "dvw", "Dvh": "dvh", "Dvmin": "dvmin",
    "Dvmax": "dvmax",
}

IMAGE_FITS = {0: "Contain", 1: "Cover", 2: "Fill", 3: "None", 4: "ScaleDown"}

DIRTY_FLAGS = ((1, "Style"), (2, "Layout"), (4, "Paint"), (8, "Render"), (16, "Resource"),
               (32, "Gpu"), (64, "Children"))


def _dirty_name(value):
    bits = _as_uint(value)
    if bits == 0:
        return "Clean"
    names = [name for mask, name in DIRTY_FLAGS if bits & mask]
    if bits & ~127:
        names.append("0x%x" % (bits & ~127))
    return "|".join(names) if names else str(bits)


def _valid(value):
    return value is not None and value.IsValid()


def _field(value, *names):
    current = value
    for name in names:
        if not _valid(current):
            return None
        child = current.GetChildMemberWithName(name)
        if _valid(child):
            current = child
            continue
        try:
            if current.GetType().IsPointerType():
                deref = current.Dereference()
                if _valid(deref):
                    grandchild = deref.GetChildMemberWithName(name)
                    if _valid(grandchild):
                        current = grandchild
                        continue
        except Exception:
            pass
        return None
    return current


def _as_uint(value, default=0):
    if not _valid(value):
        return default
    try:
        error = lldb.SBError()
        number = value.GetValueAsUnsigned(error)
        if error.Success():
            return int(number)
    except Exception:
        pass
    return default


def _as_float(value, default=0.0):
    if not _valid(value):
        return default
    try:
        text = value.GetValue()
        if text is not None:
            return float(text)
    except Exception:
        pass
    try:
        error = lldb.SBError()
        data = value.GetData()
        if data.IsValid():
            return float(data.GetFloat(error, 0))
    except Exception:
        pass
    return default


def _enum_name(value, table=None):
    number = _as_uint(value)
    try:
        if _valid(value):
            ty = value.GetType().GetUnqualifiedType()
            if ty.IsEnumType():
                members = ty.GetEnumMembers()
                for index in range(members.GetSize()):
                    member = members.GetTypeEnumMemberAtIndex(index)
                    if member.GetValueAsUnsigned() == number:
                        return member.GetName().split("::")[-1]
    except Exception:
        pass
    if table is not None:
        return table.get(number, "Unknown%d" % number)
    return str(number)


def _float_bits(payload):
    try:
        return struct.unpack("<f", struct.pack("<I", payload & 0xFFFFFFFF))[0]
    except struct.error:
        return 0.0


def _fmt_float(number):
    return "%.6g" % number


def _read_bytes(value, size):
    if not _valid(value) or size <= 0:
        return None
    address = _as_uint(value)
    if address == 0:
        return None
    size = min(size, MAX_READ_BYTES)
    try:
        process = value.GetProcess()
        error = lldb.SBError()
        data = process.ReadMemory(address, size, error)
        if not error.Success() or data is None:
            return None
        return bytes(data)
    except Exception:
        return None


def _quote(text):
    out = ['"']
    for char in text:
        code = ord(char)
        if char == '"' or char == "\\":
            out.append("\\" + char)
        elif code == 10:
            out.append("\\n")
        elif code == 9:
            out.append("\\t")
        elif 32 <= code < 127:
            out.append(char)
        elif code < 256:
            out.append("\\x%02x" % code)
        else:
            out.append("\\u%04x" % code)
    out.append('"')
    return "".join(out)


def _decode(data):
    try:
        text = data.decode("utf-8")
    except UnicodeDecodeError:
        text = data.decode("latin-1")
    if len(text) > MAX_STRING_BYTES:
        text = text[:MAX_STRING_BYTES] + "..."
    return text


def _string_data(value):
    pointer = _field(value, "_M_dataplus", "_M_p")
    length = _field(value, "_M_string_length")
    if not _valid(pointer):
        pointer = _field(value, "__data_")
        length = _field(value, "__size_")
        if not _valid(length):
            length = _field(value, "__r_", "second_")
        if not _valid(pointer):
            pointer = _field(value, "__r_", "first_", "__l", "__data_")
    if not _valid(pointer) or not _valid(length):
        return None
    return _read_bytes(pointer, _as_uint(length))


def _string_view_data(value):
    length = _field(value, "_M_len")
    pointer = _field(value, "_M_str")
    if not _valid(length):
        length = _field(value, "__size_")
        pointer = _field(value, "__data_")
    if not _valid(pointer) or not _valid(length):
        return None
    return _read_bytes(pointer, _as_uint(length))


def _string_text(value):
    if not _valid(value):
        return None
    data = _string_data(value)
    if data is None:
        data = _string_view_data(value)
    return _quote(_decode(data)) if data is not None else None


def _type_looks_like_string(value):
    try:
        name = value.GetType().GetName()
    except Exception:
        return False
    return name is not None and ("basic_string<char" in name or "basic_string_view<char" in name)


def _vector_range(value):
    if not _valid(value):
        return None
    impl = _field(value, "_M_impl")
    if _valid(impl):
        start = _field(impl, "_M_start")
        finish = _field(impl, "_M_finish")
    else:
        start = _field(value, "__begin_")
        finish = _field(value, "__end__")
    if not _valid(start) or not _valid(finish):
        return None
    try:
        element_type = start.GetType().GetPointeeType()
        element_size = element_type.GetByteSize()
        difference = _as_uint(finish) - _as_uint(start)
    except Exception:
        return None
    if element_size == 0:
        element_size = 1
    if difference < 0:
        return None
    return start, difference // element_size, element_type


def _vector_item(bounds, index):
    start, _count, element_type = bounds
    try:
        target = start.GetTarget()
        address = _as_uint(start) + index * element_type.GetByteSize()
        return target.CreateValueFromAddress("item", address, element_type)
    except Exception:
        return None


def _value_text(value):
    if not _valid(value):
        return "?"
    if _type_looks_like_string(value):
        text = _string_text(value)
        if text is not None:
            return text
    try:
        text = value.GetValue()
        if text:
            return text
    except Exception:
        pass
    try:
        summary = value.GetSummary()
        if summary:
            return summary
    except Exception:
        pass
    try:
        return value.GetType().GetName() or "?"
    except Exception:
        return "?"


def _list_text(bounds):
    start, count, _element_type = bounds
    shown = min(count, MAX_ITEMS)
    items = []
    for index in range(shown):
        item = _vector_item(bounds, index)
        items.append(_value_text(item) if _valid(item) else "?")
    text = "[" + ", ".join(items) + "]"
    if count > shown:
        text = text[:-1] + ", ... (+%d)]" % (count - shown)
    return text


def _node_summary(valobj, _internal_dict):
    try:
        parts = _field(valobj, "parts_")
        identity = _field(parts, "identity_") if _valid(parts) else None
        if not _valid(identity):
            return "Node(null)"
        node_id = _as_uint(_field(identity, "id"))
        serial = _as_uint(_field(identity, "serial"))
        kind_id = _as_uint(_field(identity, "kind", "id_"))
        kind = ELEMENT_KINDS.get(kind_id, ("#%d" % kind_id) if kind_id else "None")
        names = _field(identity, "names")
        element_id = _as_uint(_field(names, "element_id_"))
        class_list = _as_uint(_field(names, "class_list_"))
        children_count = _as_uint(_field(valobj, "children_", "size_"))
        box = _field(valobj, "bounds_")
        box_text = "(%.3g, %.3g, %.3g, %.3g)" % (
            _as_float(_field(box, "x")), _as_float(_field(box, "y")),
            _as_float(_field(box, "width")), _as_float(_field(box, "height")))
        dirty = _dirty_name(_field(valobj, "dirty_"))
        parent = _field(valobj, "parent_")
        parent_text = ""
        if _valid(parent) and _as_uint(parent) != 0:
            try:
                parent_id = _as_uint(_field(parent.Dereference(), "parts_", "identity_", "id"))
                parent_text = ", parent=%d" % parent_id
            except Exception:
                pass
        slots = _as_uint(_field(identity, "slots"))
        extra = ""
        if element_id:
            extra += ", element_id=#%d" % element_id
        if class_list:
            extra += ", class_list=#%d" % class_list
        if slots:
            extra += ", slots=0x%x" % slots
        return "Node{id=%d, serial=%d, kind=%s, children=%d, box=%s, dirty=%s%s%s}" % (
            node_id, serial, kind, children_count, box_text, dirty, parent_text, extra)
    except Exception as error:
        return "<tessera Node: %s>" % error


def _computed_value_summary(valobj, _internal_dict):
    try:
        property_name = _enum_name(_field(valobj, "id"))
        tag = _enum_name(_field(valobj, "tag"))
        unit = _enum_name(_field(valobj, "unit"))
        payload = _as_uint(_field(valobj, "payload"))
        if tag == "None":
            detail = "none"
        elif tag == "Integer":
            signed = payload - (1 << 32) if payload & 0x80000000 else payload
            detail = str(signed)
        elif tag in ("Number", "Length", "Percent", "Time", "Angle"):
            number = _fmt_float(_float_bits(payload))
            if tag == "Length":
                detail = number + UNIT_SUFFIXES.get(unit, "")
            elif tag == "Percent":
                detail = number + "%"
            elif tag == "Time":
                detail = number + ("ms" if unit == "Millis" else "s")
            elif tag == "Angle":
                detail = number + ("deg" if unit == "None" else UNIT_SUFFIXES.get(unit, ""))
            else:
                detail = number
        elif tag == "Keyword":
            detail = "keyword#%d" % payload
        elif tag == "Color":
            detail = "color#%d" % payload
        elif tag == "Symbol":
            detail = "symbol#%d" % payload
        elif tag == "Ref":
            detail = "aggregate#%d" % payload
        elif tag == "InlineKeyword":
            detail = "inline-keyword#%d" % payload
        elif tag == "InlineColor":
            detail = "inline-color#%d" % payload
        elif tag == "InlineRef":
            detail = "inline-aggregate#%d" % payload
        else:
            detail = "payload#%d" % payload
        if property_name in ("Count", "0"):
            return "ComputedValue{%s}" % detail
        return "ComputedValue{%s: %s}" % (property_name, detail)
    except Exception as error:
        return "<ComputedValue: %s>" % error


def _color_rgba_summary(valobj, _internal_dict):
    try:
        r = _as_float(_field(valobj, "r"))
        g = _as_float(_field(valobj, "g"))
        b = _as_float(_field(valobj, "b"))
        a = _as_float(_field(valobj, "a"))
        rgba = tuple(max(0, min(255, int(round(component * 255.0)))) for component in (r, g, b, a))
        return "ColorRgba{rgba(%d, %d, %d, %d) #%02x%02x%02x%02x}" % (
            rgba[0], rgba[1], rgba[2], rgba[3], rgba[0], rgba[1], rgba[2], rgba[3])
    except Exception as error:
        return "<ColorRgba: %s>" % error


def _observable_summary(valobj, _internal_dict):
    try:
        current = _value_text(_field(valobj, "value_"))
        version = _as_uint(_field(valobj, "version_"))
        nodes = _field(valobj, "nodes_")
        bounds = _vector_range(nodes) if _valid(nodes) else None
        observers = bounds[1] if bounds is not None else 0
        dirty = _as_uint(_field(valobj, "ticket_", "queued_"))
        return "Observable{value=%s, version=%d, observers=%d, dirty=%s}" % (
            current, version, observers, "true" if dirty else "false")
    except Exception as error:
        return "<Observable: %s>" % error


def _string_summary(valobj, _internal_dict):
    text = _string_text(valobj)
    return text if text is not None else "<std::string unavailable>"


def _string_view_summary(valobj, _internal_dict):
    data = _string_view_data(valobj)
    return _quote(_decode(data)) if data is not None else "<std::string_view unavailable>"


def _vector_summary(valobj, _internal_dict):
    try:
        bounds = _vector_range(valobj)
        if bounds is None:
            return "<std::vector layout unavailable>"
        return "vector(%d)%s" % (bounds[1], _list_text(bounds))
    except Exception as error:
        return "<std::vector: %s>" % error


def _string_map_summary(valobj, _internal_dict):
    try:
        entries = _field(valobj, "entries_")
        bounds = _vector_range(entries) if _valid(entries) else None
        if bounds is None:
            return "StringMap{}"
        start, count, element_type = bounds
        shown = min(count, MAX_ITEMS)
        parts = []
        for index in range(shown):
            entry = _vector_item(bounds, index)
            key = _string_text(_field(entry, "first")) if _valid(entry) else None
            val = _value_text(_field(entry, "second")) if _valid(entry) else "?"
            parts.append("%s: %s" % (key if key is not None else "?", val))
        text = "StringMap{" + ", ".join(parts)
        if count > shown:
            text += ", ... (+%d)" % (count - shown)
        return text + "}"
    except Exception as error:
        return "<StringMap: %s>" % error


def _inline_list_summary(valobj, _internal_dict):
    try:
        size = _as_uint(_field(valobj, "size_"))
        heap = _field(valobj, "heap_")
        bounds = _vector_range(heap) if _valid(heap) else None
        if bounds is not None and bounds[1] > 0:
            return "InlineList(%d)%s" % (bounds[1], _list_text(bounds))
        array = _field(valobj, "inline_")
        elems = _field(array, "_M_elems")
        if not _valid(elems):
            elems = _field(array, "__elems_")
        if not _valid(elems):
            return "InlineList(%d)" % size
        shown = min(size, MAX_ITEMS)
        items = [_value_text(elems.GetChildAtIndex(index)) for index in range(shown)]
        text = "InlineList(%d)[%s" % (size, ", ".join(items))
        if size > shown:
            text += ", ... (+%d)" % (size - shown)
        return text + "]"
    except Exception as error:
        return "<InlineList: %s>" % error


def _stage_handle_summary(valobj, _internal_dict):
    raw = _as_uint(_field(valobj, "raw_"), 0xFFFFFFFF)
    if raw == 0xFFFFFFFF:
        return "Handle{invalid}"
    return "Handle{index=%d, generation=%d}" % (raw & ((1 << 20) - 1), raw >> 20)


def _remote_image_binding_summary(valobj, _internal_dict):
    try:
        leases = _field(valobj, "leases_")
        bounds = _vector_range(leases) if _valid(leases) else None
        count = bounds[1] if bounds is not None else 0
        urls = []
        if bounds is not None:
            for index in range(min(count, MAX_ITEMS)):
                lease = _vector_item(bounds, index)
                text = _string_text(_field(lease, "url")) if _valid(lease) else None
                if text is not None:
                    urls.append(text)
        detached = _as_uint(_field(valobj, "detached_"))
        ambient = _as_uint(_field(valobj, "ambient_"))
        suffix = (" " + ", ".join(urls)) if urls else ""
        return "RemoteImageBinding{leases=%d, detached=%s, ambient=%s%s}" % (
            count, "true" if detached else "false", "true" if ambient else "false", suffix)
    except Exception as error:
        return "<RemoteImageBinding: %s>" % error


def _image_draw_summary(valobj, _internal_dict):
    try:
        asset = _string_text(_field(valobj, "asset"))
        rect = _field(valobj, "rect")
        rect_text = "(%.3g, %.3g, %.3g, %.3g)" % (
            _as_float(_field(rect, "x")), _as_float(_field(rect, "y")),
            _as_float(_field(rect, "width")), _as_float(_field(rect, "height")))
        width = _as_uint(_field(valobj, "raster_width"))
        height = _as_uint(_field(valobj, "raster_height"))
        fit_id = _as_uint(_field(valobj, "fit"))
        fit = IMAGE_FITS.get(fit_id, str(fit_id))
        return "ImageDraw{asset=%s, rect=%s, raster=%dx%d, fit=%s}" % (
            asset if asset is not None else '""', rect_text, width, height, fit)
    except Exception as error:
        return "<ImageDraw: %s>" % error


def _simple_struct(type_label, fields):
    def summary(valobj, _internal_dict):
        try:
            parts = []
            for name in fields:
                field = _field(valobj, name)
                if _valid(field):
                    parts.append("%s=%d" % (name, _as_uint(field)))
            return "%s{%s}" % (type_label, ", ".join(parts))
        except Exception as error:
            return "<%s: %s>" % (type_label, error)
    return summary


def __lldb_init_module(debugger, internal_dict):
    module = __name__
    registrations = [
        (r"^tessera::ui::Node$", "tessera_node", _node_summary),
        (r"^tessera::ui::style::ComputedValue$", "tessera_computed_value",
         _computed_value_summary),
        (r"^tessera::ui::style::ColorRgba$", "tessera_color_rgba", _color_rgba_summary),
        (r"^tessera::appfw::Observable<.*>$", "tessera_observable", _observable_summary),
        (r"^std::__cxx11::basic_string<char.*", "tessera_string_cxx11", _string_summary),
        (r"^std::basic_string<char.*", "tessera_string", _string_summary),
        (r"^std::__cxx11::basic_string_view<char.*", "tessera_string_view_cxx11",
         _string_view_summary),
        (r"^std::basic_string_view<char.*", "tessera_string_view", _string_view_summary),
        (r"^std::vector<.*>$", "tessera_vector", _vector_summary),
        (r"^tessera::ui::StringMap<.*>$", "tessera_string_map", _string_map_summary),
        (r"^tessera::ui::style::InlineList<.*>$", "tessera_inline_list",
         _inline_list_summary),
        (r"^tessera::stage::Handle$", "tessera_stage_handle", _stage_handle_summary),
        (r"^tessera::ui::paint::RemoteImageBinding$", "tessera_remote_image_binding",
         _remote_image_binding_summary),
        (r"^tessera::ui::paint::ImageDraw$", "tessera_image_draw", _image_draw_summary),
        (r"^tessera::runtime::TimerId$", "tessera_timer_id",
         _simple_struct("TimerId", ("slot", "generation"))),
        (r"^tessera::appfw::WindowId$", "tessera_window_id",
         _simple_struct("WindowId", ("value",))),
        (r"^tessera::appfw::QueryId$", "tessera_query_id",
         _simple_struct("QueryId", ("value",))),
        (r"^tessera::appfw::ServiceId$", "tessera_service_id",
         _simple_struct("ServiceId", ("value",))),
        (r"^tessera::ui::virtualization::VirtualItemId$", "tessera_virtual_item_id",
         _simple_struct("VirtualItemId", ("value",))),
    ]
    for regex, _name, function in registrations:
        debugger.HandleCommand(
            'type summary add -x "%s" -F "%s.%s"' % (
                regex, module, function.__name__))
