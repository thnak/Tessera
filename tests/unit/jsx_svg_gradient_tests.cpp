// SPDX-License-Identifier: MIT
//
// SVG paint-server gradients in the `<svg>` rewrite (issue #1159): `<linearGradient>` and
// `<radialGradient>` in `<defs>` resolve into canonical `fillGradient`/`strokeGradient`
// descriptors, `href`/`xlinkHref` inheritance fills the gaps, and unsupported forms are named
// TESSERA_JSX_SUBSET_SVG diagnostics.

#include "jsx_svg_rewrite_util.hpp"

#include <string>
#include <string_view>

namespace {

using jsx_svg_rewrite::rewrite;
using jsx_test::check;
using jsx_test::check_eq;
using namespace jsx_test;

constexpr std::string_view kSvg = "TESSERA_JSX_SUBSET_SVG";

void same(std::string_view written, std::string_view stands_for, std::string_view message) {
    const auto out = rewrite(written);
    check_eq(out.codes, "", std::string(message) + ": no diagnostic");
    check_eq(out.dumped, dump_module(jsx_svg_rewrite::wrap(stands_for)), message);
}

// Builds an SVG around `children` with the standard 24x24 literal size.
std::string svg(std::string_view children) {
    return "<svg viewBox=\"0 0 24 24\" width={24} height={24}>" + std::string(children) + "</svg>";
}

void test_linear_fill() {
    same(R"svg(<svg viewBox="0 0 24 24" width={24} height={24}>
        <defs><linearGradient id="g" x1="0" y1="0" x2="1" y2="0">
          <stop offset="0" stopColor="#ff0000" />
          <stop offset="1" stopColor="#0000ff" stopOpacity={0.5} />
        </linearGradient></defs>
        <rect x="0" y="0" width="24" height="24" fill="url(#g)" />
      </svg>)svg",
         "<Path d=\"M0 0H24V24H0Z\" viewBox=\"0 0 24 24\" "
         "fillGradient=\"linear|bbox|pad|none|0,0,1,0|0:#ff0000ff,1:#0000ff80\" "
         "style={{ width: 24, height: 24 }} />",
         "a linear gradient resolves into the canonical fillGradient descriptor");
    same(svg(R"svg(<defs><linearGradient id="g" x1="0" y1="0" x2="1" y2="1">
          <stop offset="0" stopColor="#fff" />
          <stop offset="100%" stopColor="#000" />
        </linearGradient></defs>
        <path d="M0 0h1" stroke="url(#g)" strokeWidth={2} fill="none" />)svg"),
         "<Path d=\"M0 0h1\" viewBox=\"0 0 24 24\" fill=\"none\" strokeWidth={2} "
         "strokeGradient=\"linear|bbox|pad|none|0,0,1,1|0:#ffffffff,1:#000000ff\" "
         "style={{ width: 24, height: 24 }} />",
         "a stroke paint server becomes strokeGradient beside strokeWidth");
}

void test_radial_and_inheritance() {
    same(svg(R"svg(<defs>
          <linearGradient id="base" x1="0" y1="0" x2="1" y2="1">
            <stop offset="0" stopColor="#112233" />
            <stop offset="1" stopColor="#445566" />
          </linearGradient>
          <linearGradient id="g" href="#base" gradientUnits="userSpaceOnUse" x2="24" y2="0"
            spreadMethod="reflect" gradientTransform="translate(2 3)" />
        </defs>
        <path d="M0 0h24v24" fill="url(#g)" />)svg"),
         "<Path d=\"M0 0h24v24\" viewBox=\"0 0 24 24\" "
         "fillGradient=\"linear|user|reflect|matrix=1,0,0,1,2,3|0,0,24,0|"
         "0:#112233ff,1:#445566ff\" style={{ width: 24, height: 24 }} />",
         "href inherits stops/attributes; userSpaceOnUse coordinates and transform stay explicit");
    same(svg(R"svg(<defs>
          <radialGradient id="r" gradientUnits="userSpaceOnUse" cx="12" cy="12" r="8"
            spreadMethod="repeat">
            <stop offset="0" stopColor="#ff0000" />
            <stop offset="1" stopColor="#0000ff" />
          </radialGradient>
        </defs>
        <circle cx="12" cy="12" r="12" fill="url(#r)" />)svg"),
         "<Path d=\"M0 12A12 12 0 1 0 24 12A12 12 0 1 0 0 12Z\" viewBox=\"0 0 24 24\" "
         "fillGradient=\"radial|user|repeat|none|12,12,8,12,12,0|"
         "0:#ff0000ff,1:#0000ffff\" style={{ width: 24, height: 24 }} />",
         "a radial gradient keeps cx/cy/r and defaults focal point to the centre");
}

void test_group_and_xlink() {
    same(svg(R"svg(<defs>
          <linearGradient id="g" x1="0" y1="0" x2="1" y2="0">
            <stop offset="0" stopColor="#000000" />
            <stop offset="1" stopColor="#ffffff" />
          </linearGradient>
        </defs>
        <g fill="url(#g)"><rect x="0" y="0" width="4" height="4" /></g>)svg"),
         "<Path d=\"M0 0H4V4H0Z\" viewBox=\"0 0 24 24\" "
         "fillGradient=\"linear|bbox|pad|none|0,0,1,0|0:#000000ff,1:#ffffffff\" "
         "style={{ width: 24, height: 24 }} />",
         "a group paint server inherits to its shape");
    same(svg(R"svg(<defs>
          <linearGradient id="a" x1="0" y1="0" x2="1" y2="0">
            <stop offset="0" stopColor="#000000" />
          </linearGradient>
          <linearGradient id="b" xlinkHref="#a" gradientUnits="userSpaceOnUse" x2="24" />
        </defs>
        <path d="M0 0h1" fill="url(#b)" />)svg"),
         "<Path d=\"M0 0h1\" viewBox=\"0 0 24 24\" "
         "fillGradient=\"linear|user|pad|none|0,0,24,0|0:#000000ff\" "
         "style={{ width: 24, height: 24 }} />",
         "xlinkHref inherits the template and user-space defaults fill x1/y1");
    same(svg(R"svg(<defs>
          <linearGradient id="g" x1="0" y1="0" x2="1" y2="0">
            <stop offset="0" stopColor="#000000" />
          </linearGradient>
        </defs>
        <g fill="url(#g)"><path d="M0 0h1" fill="red" /></g>)svg"),
         "<Path d=\"M0 0h1\" viewBox=\"0 0 24 24\" fill=\"red\" "
         "style={{ width: 24, height: 24 }} />",
         "a shape's solid fill replaces the inherited gradient");
}

void test_rejections() {
    const auto rejects = [](std::string_view written, std::string_view message) {
        const auto out = rewrite(written);
        check_eq(out.codes, std::string(kSvg) + ";", message);
        check(out.error, std::string(message) + ": is an error");
        check(!out.suggestion.empty(), std::string(message) + ": carries the fix");
        check(out.message.find("TESSERA_JSX_SUBSET_SVG") == std::string::npos,
              std::string(message) + ": message is human readable");
    };
    rejects("<svg viewBox=\"0 0 24 24\"><linearGradient id=\"g\"><stop offset=\"0\" "
            "stopColor=\"#000\" /></linearGradient><path d=\"M0 0\" /></svg>",
            "a gradient outside <defs> is rejected");
    rejects(svg("<path d=\"M0 0\" fill=\"url(#missing)\" />"),
            "a dangling paint-server reference is rejected");
    rejects(svg("<path d=\"M0 0\" fill=\"url(https://example.com/g.svg#g)\" />"),
            "an external paint server is rejected");
    rejects(svg("<path d=\"M0 0\" fill=\"url(#g) red\" />"),
            "a paint server with fallback is rejected");
    rejects(svg(R"svg(<defs>
          <linearGradient id="g"><stop offset="0" stopColor="#000" /></linearGradient>
          <path id="g" d="M0 0" />
        </defs><path d="M0 0" fill="url(#g)" />)svg"),
            "a duplicate gradient/shape id is rejected");
    rejects(svg(R"svg(<defs>
          <linearGradient id="a" href="#b"><stop offset="0" stopColor="#000" /></linearGradient>
          <linearGradient id="b" href="#a"><stop offset="0" stopColor="#fff" /></linearGradient>
        </defs><path d="M0 0" fill="url(#a)" />)svg"),
            "an href cycle is rejected");
    rejects(svg(R"svg(<defs>
          <radialGradient id="r"><stop offset="0" stopColor="#000" /></radialGradient>
          <linearGradient id="l" href="#r"><stop offset="0" stopColor="#000" /></linearGradient>
        </defs><path d="M0 0" fill="url(#l)" />)svg"),
            "href across gradient kinds is rejected");
    rejects(svg(R"svg(<defs>
          <linearGradient id="g" href="#nope"><stop offset="0" stopColor="#000" /></linearGradient>
        </defs><path d="M0 0" fill="url(#g)" />)svg"),
            "href to a missing gradient is rejected");
    rejects(svg(R"svg(<defs>
          <linearGradient id="g" x1="0" y1="0" x2="1" y2="0">
            <stop offset="0" stopColor="red" />
          </linearGradient>
        </defs><path d="M0 0" fill="url(#g)" />)svg"),
            "a non-hex stop colour is rejected");
    rejects(svg(R"svg(<defs>
          <linearGradient id="g" x1="0" y1="0" x2="1" y2="0">
            <stop offset="1" stopColor="#000" />
            <stop offset="0.5" stopColor="#fff" />
          </linearGradient>
        </defs><path d="M0 0" fill="url(#g)" />)svg"),
            "decreasing stop offsets are rejected");
    rejects(svg(R"svg(<defs>
          <linearGradient id="g" x1="50%" y1="0" x2="1" y2="0">
            <stop offset="0" stopColor="#000" />
            <stop offset="1" stopColor="#fff" />
          </linearGradient>
        </defs><path d="M0 0" fill="url(#g)" />)svg"),
            "a percentage gradient coordinate is rejected");
    rejects(svg(R"svg(<defs>
          <linearGradient id="g" gradientUnits="userSpaceOnUse" x1="0" y1="0">
            <stop offset="0" stopColor="#000" />
          </linearGradient>
        </defs><path d="M0 0" fill="url(#g)" />)svg"),
            "a user-space linear gradient needs x2");
    rejects(svg(R"svg(<defs>
          <radialGradient id="g" gradientUnits="userSpaceOnUse" cx="1" cy="1">
            <stop offset="0" stopColor="#000" />
          </radialGradient>
        </defs><path d="M0 0" fill="url(#g)" />)svg"),
            "a user-space radial gradient needs r");
    rejects(svg(R"svg(<defs>
          <linearGradient id="g" foo="1">
            <stop offset="0" stopColor="#000" />
          </linearGradient>
        </defs><path d="M0 0" fill="url(#g)" />)svg"),
            "an unknown gradient attribute is rejected");
    rejects(svg(R"svg(<defs>
          <linearGradient id="g" />
        </defs><path d="M0 0" fill="url(#g)" />)svg"),
            "a gradient with no stops is rejected");
    rejects(svg(R"svg(<defs>
          <linearGradient id="g">
            <stop offset="0" stopColor="#000" stopOpacity="half" />
          </linearGradient>
        </defs><path d="M0 0" fill="url(#g)" />)svg"),
            "a non-numeric stopOpacity is rejected");
    rejects(svg(R"svg(<defs>
          <linearGradient id="g"><stop offset="0" stopColor="#000" /><tspan /></linearGradient>
        </defs><path d="M0 0" fill="url(#g)" />)svg"),
            "a non-stop gradient child is rejected");
}

} // namespace

int main() {
    test_linear_fill();
    test_radial_and_inheritance();
    test_group_and_xlink();
    test_rejections();
    return finish("jsx svg gradient tests");
}
