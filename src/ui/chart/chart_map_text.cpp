// SPDX-License-Identifier: MIT
//
// Text of the map charts: tooltip lines, the live-region sentence, the description and the data
// table fallback for assistive technology.

#include "chart_map_internal.hpp"

#include <algorithm>

namespace tessera::ui::chart {

std::vector<std::string> map_tooltip_lines(const MapScene& scene, std::size_t item) {
    if (item >= scene.items.size()) {
        return {};
    }
    const MapItem& it = scene.items[item];
    std::vector<std::string> lines{it.title};
    switch (it.kind) {
    case MapItemKind::Region:
        lines.push_back(it.has_value ? it.value_text : "No data");
        if (it.drillable) {
            lines.push_back("Click to open");
        }
        break;
    case MapItemKind::Bubble:
        lines.push_back(it.value_text);
        if (it.count > 1) {
            lines.push_back("Click to zoom in");
        }
        break;
    case MapItemKind::Arc:
        lines.push_back("Flow " + it.value_text);
        break;
    case MapItemKind::Marker:
        break;
    }
    return lines;
}

std::string map_item_text(const MapScene& scene, std::size_t item) {
    if (item >= scene.items.size()) {
        return {};
    }
    const MapItem& it = scene.items[item];
    if (it.kind == MapItemKind::Marker) {
        return it.title;
    }
    return it.title + ": " + (it.has_value ? it.value_text : "no data");
}

MapDataTable map_data_table(const MapSpec& spec, const MapPack& pack) {
    MapDataTable t;
    const MapGeometry* geometry = pack.geometries.find(spec.geometry);
    if (geometry == nullptr) {
        return t;
    }
    const auto number = [&](double v) {
        return format_chart_number(v, spec.options.value_format, 2);
    };
    if (spec.kind == MapKind::Arcs) {
        t.header = {"From", "To", "Value"};
        const auto name_of = [&](const std::string& key) {
            if (const MapPlace* p = pack.place(key)) {
                return p->name;
            }
            const std::size_t r = map_region_index(*geometry, key);
            return r == kMatrixNone ? key : geometry->regions[r].name;
        };
        for (const MapFlow& f : spec.flows) {
            t.rows.push_back({name_of(f.from), name_of(f.to), number(f.value)});
        }
        return t;
    }
    t.header = {"Region", "Key", "Value"};
    std::vector<MapDatum> region_data;
    for (const MapDatum& d : spec.data) {
        const MapPlace* place = pack.place(d.key);
        if (spec.kind == MapKind::Bubble && map_region_index(*geometry, d.key) == kMatrixNone &&
            place != nullptr) {
            t.rows.push_back({place->name, place->key, number(d.value)});
        } else {
            region_data.push_back(d);
        }
    }
    MapJoinOptions join;
    join.fuzzy = spec.options.fuzzy_join;
    const MapJoin joined = map_join(*geometry, region_data, join);
    std::vector<std::vector<std::string>> regions;
    for (std::size_t r = 0; r < geometry->regions.size(); ++r) {
        const std::size_t d = joined.datum_of_region[r];
        regions.push_back({geometry->regions[r].name, geometry->regions[r].key,
                           d == kMatrixNone ? std::string{} : number(region_data[d].value)});
    }
    std::sort(regions.begin(), regions.end());
    regions.insert(regions.end(), t.rows.begin(), t.rows.end());
    t.rows = std::move(regions);
    return t;
}

std::string describe_map(const MapSpec& spec, const MapPack& pack) {
    const MapDataTable table = map_data_table(spec, pack);
    std::string out = std::string(spec.kind == MapKind::Arcs     ? "Route map"
                                  : spec.kind == MapKind::Bubble ? "Bubble map"
                                                                 : "Choropleth map") +
                      " of " + spec.geometry;
    if (!spec.options.title.empty()) {
        out += ", " + spec.options.title;
    }
    out += ": ";
    std::size_t shown = 0;
    for (const auto& row : table.rows) {
        if (shown == 40) {
            out += "and " + std::to_string(table.rows.size() - shown) + " more";
            return out;
        }
        if (shown > 0) {
            out += "; ";
        }
        if (spec.kind == MapKind::Arcs) {
            out += row[0] + " to " + row[1] + " " + row[2];
        } else {
            out += row[0] + " " + (row[2].empty() ? "no data" : row[2]);
        }
        ++shown;
    }
    if (shown == 0) {
        out += "no data";
    }
    return out;
}

} // namespace tessera::ui::chart
