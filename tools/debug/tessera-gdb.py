# SPDX-License-Identifier: MIT
"""gdb pretty-printers for the Tessera runtime types a developer inspects (issue #1843).

The installed copy lives under `<prefix>/lib/debug/tessera-gdb.py`. Load it explicitly:

    (gdb) source <prefix>/lib/debug/tessera-gdb.py

or auto-load every script in that directory from your `.gdbinit`:

    add-auto-load-scripts-directory <prefix>/lib/debug

Nothing here calls into the inferior: every value is read from memory by field name, so a printer
never runs app code, allocates in the stopped process or blocks on a UI-thread table lock. A type
whose layout is not recognized falls back to gdb's normal rendering.

Printers cover `ui::Node`, `ui::style::ComputedValue` and `ColorRgba`, `appfw::Observable<T>`,
`ui::StringMap<V>`, `ui::style::InlineList<T, N>`, `stage::Handle`, the runtime id structs, the
image types (`RemoteImageBinding`, `ImageDraw`) and `std::string`/`std::string_view`/`std::vector`
(with a small element cap, because the framework links libstdc++ statically and the distro's
pretty-printers may not be loaded).
"""

import struct

import gdb
import gdb.printing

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
    bits = _as_int(value)
    if bits == 0:
        return "Clean"
    names = [name for mask, name in DIRTY_FLAGS if bits & mask]
    if bits & ~127:
        names.append("0x%x" % (bits & ~127))
    return "|".join(names) if names else str(bits)


def _field(value, *names):
    current = value
    for name in names:
        if current is None:
            return None
        try:
            current = current[name]
            continue
        except (KeyError, TypeError, gdb.error):
            pass
        try:
            if current.type.strip_typedefs().code == gdb.TYPE_CODE_PTR:
                current = current.dereference()[name]
                continue
        except Exception:
            pass
        return None
    return current


def _as_int(value, default=0):
    if value is None:
        return default
    try:
        return int(value)
    except (gdb.error, TypeError, ValueError):
        return default


def _as_float(value, default=0.0):
    if value is None:
        return default
    try:
        return float(value)
    except (gdb.error, TypeError, ValueError):
        return default


def _type_name(value):
    try:
        return str(value.type.strip_typedefs().unqualified())
    except Exception:
        try:
            return str(value.type.strip_typedefs())
        except Exception:
            return ""


def _enum_name(value, table=None):
    number = _as_int(value)
    try:
        ty = value.type.strip_typedefs().unqualified()
        if ty.code == gdb.TYPE_CODE_ENUM:
            for field in ty.fields():
                if getattr(field, "enumval", None) == number:
                    return field.name.split("::")[-1]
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
    return ("%.6g" % number)


def _read_bytes(address, size):
    if address == 0 or size <= 0:
        return None
    size = min(size, MAX_READ_BYTES)
    try:
        return bytes(gdb.selected_inferior().read_memory(address, size))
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
    """Bytes of a libstdc++ `basic_string<char>` (SSO or heap), or None."""
    pointer = _field(value, "_M_dataplus", "_M_p")
    length = _field(value, "_M_string_length")
    if pointer is None:
        # libc++ layout: `__r_.first().__l.__data_` / `__data_`, `__size_`/`__short_.__size_`.
        pointer = _field(value, "__data_")
        if pointer is None:
            pointer = _field(value, "__r_", "first_", "__l", "__data_")
        length = _field(value, "__size_")
        if length is None:
            length = _field(value, "__r_", "second_")
    return _read_bytes(_as_int(pointer), _as_int(length))


def _string_view_data(value):
    length = _field(value, "_M_len")
    pointer = _field(value, "_M_str")
    if length is None:
        length = _field(value, "__size_")
        pointer = _field(value, "__data_")
    if length is None or pointer is None:
        return None
    return _read_bytes(_as_int(pointer), _as_int(length))


def _string_text(value):
    data = _string_data(value)
    if data is None:
        data = _string_view_data(value)
    return _quote(_decode(data)) if data is not None else None


def _vector_range(value):
    """`(start_pointer, count)` for a libstdc++/libc++ `std::vector<T>`, or None."""
    impl = _field(value, "_M_impl")
    if impl is not None:
        start = _field(impl, "_M_start")
        finish = _field(impl, "_M_finish")
    else:
        start = _field(value, "__begin_")
        finish = _field(value, "__end__")
    if start is None or finish is None:
        return None
    try:
        difference = _as_int(finish) - _as_int(start)
        target = start.type.strip_typedefs().target()
        element_size = int(target.sizeof)
    except Exception:
        return None
    if difference < 0 or element_size <= 0:
        return None
    return start, difference // element_size


def _vector_item(start, index):
    try:
        return (start + index).dereference()
    except Exception:
        return None


def _value_text(value, depth=0):
    if value is None:
        return "?"
    try:
        if depth >= 2:
            return "..."
        return value.format_string(pretty_printers=True, max_elements=MAX_ITEMS, max_depth=1)
    except Exception:
        try:
            return str(value)
        except Exception:
            return "?"


def _list_text(start, count):
    shown = min(count, MAX_ITEMS)
    items = []
    for index in range(shown):
        item = _vector_item(start, index)
        items.append(_value_text(item) if item is not None else "?")
    text = "[" + ", ".join(items) + "]"
    if count > shown:
        text = text[:-1] + ", ... (+%d)]" % (count - shown)
    return text


class NodePrinter(gdb.printing.PrettyPrinter):
    def __init__(self, value):
        super().__init__("Node")
        self.value = value

    def to_string(self):
        try:
            value = self.value
            parts = _field(value, "parts_")
            identity = _field(parts, "identity_") if parts is not None else None
            if identity is None:
                return "Node(null)"
            node_id = _as_int(_field(identity, "id"))
            serial = _as_int(_field(identity, "serial"))
            kind_id = _as_int(_field(identity, "kind", "id_"))
            kind = ELEMENT_KINDS.get(kind_id, ("#%d" % kind_id) if kind_id else "None")
            names = _field(identity, "names")
            element_id = _as_int(_field(names, "element_id_"))
            class_list = _as_int(_field(names, "class_list_"))
            children = _field(value, "children_")
            children_count = _as_int(_field(children, "size_"))
            box = _field(value, "bounds_")
            box_text = "(%.3g, %.3g, %.3g, %.3g)" % (
                _as_float(_field(box, "x")), _as_float(_field(box, "y")),
                _as_float(_field(box, "width")), _as_float(_field(box, "height")))
            dirty = _dirty_name(_field(value, "dirty_"))
            parent = _field(value, "parent_")
            parent_text = ""
            if parent is not None and _as_int(parent) != 0:
                parent_id = _as_int(_field(parent.dereference(), "parts_", "identity_", "id"), -1)
                parent_text = ", parent=%d" % parent_id if parent_id >= 0 else ""
            slots = _as_int(_field(identity, "slots"))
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


class ComputedValuePrinter(gdb.printing.PrettyPrinter):
    def __init__(self, value):
        super().__init__("ComputedValue")
        self.value = value

    def to_string(self):
        try:
            value = self.value
            property_name = _enum_name(_field(value, "id"))
            tag = _enum_name(_field(value, "tag"))
            unit = _enum_name(_field(value, "unit"))
            payload = _as_int(_field(value, "payload"))
            detail = ""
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


class ColorRgbaPrinter(gdb.printing.PrettyPrinter):
    def __init__(self, value):
        super().__init__("ColorRgba")
        self.value = value

    def to_string(self):
        try:
            value = self.value
            r = _as_float(_field(value, "r"))
            g = _as_float(_field(value, "g"))
            b = _as_float(_field(value, "b"))
            a = _as_float(_field(value, "a"))
            rgba = tuple(max(0, min(255, int(round(component * 255.0)))) for component in (r, g, b, a))
            return "ColorRgba{rgba(%d, %d, %d, %d) #%02x%02x%02x%02x}" % (
                rgba[0], rgba[1], rgba[2], rgba[3], rgba[0], rgba[1], rgba[2], rgba[3])
        except Exception as error:
            return "<ColorRgba: %s>" % error


class ObservablePrinter(gdb.printing.PrettyPrinter):
    def __init__(self, value):
        super().__init__("Observable")
        self.value = value

    def to_string(self):
        try:
            value = self.value
            current = _value_text(_field(value, "value_"))
            version = _as_int(_field(value, "version_"))
            nodes = _field(value, "nodes_")
            observers = 0
            if nodes is not None:
                bounds = _vector_range(nodes)
                if bounds is not None:
                    observers = bounds[1]
            dirty = _as_int(_field(value, "ticket_", "queued_"))
            return "Observable{value=%s, version=%d, observers=%d, dirty=%s}" % (
                current, version, observers, "true" if dirty else "false")
        except Exception as error:
            return "<Observable: %s>" % error


class StringPrinter(gdb.printing.PrettyPrinter):
    def __init__(self, value):
        super().__init__("string")
        self.value = value

    def to_string(self):
        try:
            text = _string_text(self.value)
            return text if text is not None else "<std::string unavailable>"
        except Exception as error:
            return "<std::string: %s>" % error


class StringViewPrinter(gdb.printing.PrettyPrinter):
    def __init__(self, value):
        super().__init__("string_view")
        self.value = value

    def to_string(self):
        try:
            data = _string_view_data(self.value)
            return _quote(_decode(data)) if data is not None else "<std::string_view unavailable>"
        except Exception as error:
            return "<std::string_view: %s>" % error


class VectorPrinter(gdb.printing.PrettyPrinter):
    def __init__(self, value):
        super().__init__("vector")
        self.value = value

    def to_string(self):
        try:
            bounds = _vector_range(self.value)
            if bounds is None:
                return "<std::vector layout unavailable>"
            return "vector(%d)%s" % (bounds[1], _list_text(bounds[0], bounds[1]))
        except Exception as error:
            return "<std::vector: %s>" % error


class StringMapPrinter(gdb.printing.PrettyPrinter):
    def __init__(self, value):
        super().__init__("StringMap")
        self.value = value

    def to_string(self):
        try:
            entries = _field(self.value, "entries_")
            bounds = _vector_range(entries) if entries is not None else None
            if bounds is None:
                return "StringMap{}"
            start, count = bounds
            shown = min(count, MAX_ITEMS)
            parts = []
            for index in range(shown):
                entry = _vector_item(start, index)
                key = _string_text(_field(entry, "first")) if entry is not None else None
                val = _value_text(_field(entry, "second")) if entry is not None else "?"
                parts.append("%s: %s" % (key if key is not None else "?", val))
            text = "StringMap{" + ", ".join(parts)
            if count > shown:
                text += ", ... (+%d)" % (count - shown)
            return text + "}"
        except Exception as error:
            return "<StringMap: %s>" % error


class InlineListPrinter(gdb.printing.PrettyPrinter):
    def __init__(self, value):
        super().__init__("InlineList")
        self.value = value

    def to_string(self):
        try:
            value = self.value
            size = _as_int(_field(value, "size_"))
            heap = _field(value, "heap_")
            bounds = _vector_range(heap) if heap is not None else None
            if bounds is not None and bounds[1] > 0:
                return "InlineList(%d)%s" % (bounds[1], _list_text(bounds[0], bounds[1]))
            array = _field(value, "inline_")
            elems = _field(array, "_M_elems")
            if elems is None:
                elems = _field(array, "__elems_")
            if elems is None:
                return "InlineList(%d)" % size
            shown = min(size, MAX_ITEMS)
            items = [_value_text(elems[index]) for index in range(shown)]
            text = "InlineList(%d)[%s" % (size, ", ".join(items))
            if size > shown:
                text += ", ... (+%d)" % (size - shown)
            return text + "]"
        except Exception as error:
            return "<InlineList: %s>" % error


class StageHandlePrinter(gdb.printing.PrettyPrinter):
    def __init__(self, value):
        super().__init__("Handle")
        self.value = value

    def to_string(self):
        raw = _as_int(_field(self.value, "raw_"), 0xFFFFFFFF)
        if raw == 0xFFFFFFFF:
            return "Handle{invalid}"
        return "Handle{index=%d, generation=%d}" % (raw & ((1 << 20) - 1), raw >> 20)


class SimpleStructPrinter(gdb.printing.PrettyPrinter):
    def __init__(self, value, type_label, fields):
        super().__init__(type_label)
        self.value = value
        self.type_label = type_label
        self.fields = fields

    def to_string(self):
        parts = []
        for name in self.fields:
            field = _field(self.value, name)
            if field is not None:
                parts.append("%s=%d" % (name, _as_int(field)))
        return "%s{%s}" % (self.type_label, ", ".join(parts))


class RemoteImageBindingPrinter(gdb.printing.PrettyPrinter):
    def __init__(self, value):
        super().__init__("RemoteImageBinding")
        self.value = value

    def to_string(self):
        try:
            value = self.value
            leases = _field(value, "leases_")
            bounds = _vector_range(leases) if leases is not None else None
            count = bounds[1] if bounds is not None else 0
            urls = []
            if bounds is not None:
                for index in range(min(count, MAX_ITEMS)):
                    lease = _vector_item(bounds[0], index)
                    text = _string_text(_field(lease, "url")) if lease is not None else None
                    if text is not None:
                        urls.append(text)
            detached = _as_int(_field(value, "detached_"))
            ambient = _as_int(_field(value, "ambient_"))
            suffix = (" " + ", ".join(urls)) if urls else ""
            return "RemoteImageBinding{leases=%d, detached=%s, ambient=%s%s}" % (
                count, "true" if detached else "false", "true" if ambient else "false", suffix)
        except Exception as error:
            return "<RemoteImageBinding: %s>" % error


class ImageDrawPrinter(gdb.printing.PrettyPrinter):
    def __init__(self, value):
        super().__init__("ImageDraw")
        self.value = value

    def to_string(self):
        try:
            value = self.value
            asset = _string_text(_field(value, "asset"))
            rect = _field(value, "rect")
            rect_text = "(%.3g, %.3g, %.3g, %.3g)" % (
                _as_float(_field(rect, "x")), _as_float(_field(rect, "y")),
                _as_float(_field(rect, "width")), _as_float(_field(rect, "height")))
            width = _as_int(_field(value, "raster_width"))
            height = _as_int(_field(value, "raster_height"))
            fit_id = _as_int(_field(value, "fit"))
            fit = IMAGE_FITS.get(fit_id, str(fit_id))
            return "ImageDraw{asset=%s, rect=%s, raster=%dx%d, fit=%s}" % (
                asset if asset is not None else '""', rect_text, width, height, fit)
        except Exception as error:
            return "<ImageDraw: %s>" % error


def build_pretty_printer():
    printers = gdb.printing.RegexpCollectionPrettyPrinter("tessera")
    printers.add_printer("Node", r"^tessera::ui::Node$", NodePrinter)
    printers.add_printer("ComputedValue", r"^tessera::ui::style::ComputedValue$",
                         ComputedValuePrinter)
    printers.add_printer("ColorRgba", r"^tessera::ui::style::ColorRgba$", ColorRgbaPrinter)
    printers.add_printer("Observable", r"^tessera::appfw::Observable<.*>$", ObservablePrinter)
    printers.add_printer("std::string", r"^std::(__cxx11::)?basic_string<char", StringPrinter)
    printers.add_printer("std::string_view", r"^std::(__cxx11::)?basic_string_view<char",
                         StringViewPrinter)
    printers.add_printer("std::vector", r"^std::vector<.*>$", VectorPrinter)
    printers.add_printer("StringMap", r"^tessera::ui::StringMap<.*>$", StringMapPrinter)
    printers.add_printer("InlineList", r"^tessera::ui::style::InlineList<.*>$",
                         InlineListPrinter)
    printers.add_printer("stage::Handle", r"^tessera::stage::Handle$", StageHandlePrinter)
    printers.add_printer("RemoteImageBinding", r"^tessera::ui::paint::RemoteImageBinding$",
                         RemoteImageBindingPrinter)
    printers.add_printer("ImageDraw", r"^tessera::ui::paint::ImageDraw$", ImageDrawPrinter)

    simple = {
        r"^tessera::runtime::TimerId$": ("TimerId", ("slot", "generation")),
        r"^tessera::appfw::WindowId$": ("WindowId", ("value",)),
        r"^tessera::appfw::QueryId$": ("QueryId", ("value",)),
        r"^tessera::appfw::ServiceId$": ("ServiceId", ("value",)),
        r"^tessera::ui::virtualization::VirtualItemId$": ("VirtualItemId", ("value",)),
    }
    for regex, (label, fields) in simple.items():
        printers.add_printer(label, regex,
                             lambda value, label=label, fields=fields:
                             SimpleStructPrinter(value, label, fields))
    return printers


def register_pretty_printers(obj=None):
    if obj is None:
        try:
            obj = gdb.current_objfile()
        except Exception:
            obj = None
    gdb.printing.register_pretty_printer(obj, build_pretty_printer(), replace=True)


register_pretty_printers()
