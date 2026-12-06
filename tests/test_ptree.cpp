// frontend/ptree.hpp, which replaced boost::property_tree: res/config.xml read as Boost read it, values put and
// read back, a write and a re-read giving the same tree, and attributes, comments and escapes.
#include <cstdio>
#include <string>

#include "frontend/ptree.hpp"

static int failures = 0;

#define CHECK(cond) do { if (!(cond)) { std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); failures++; } } while (0)

static bool same(const cbxml::ptree& a, const cbxml::ptree& b)
{
    if (a.data != b.data || a.children.size() != b.children.size()) return false;
    for (size_t i = 0; i < a.children.size(); i++)
        if (a.children[i].first != b.children[i].first || !same(a.children[i].second, b.children[i].second))
            return false;
    return true;
}

int main()
{
    using cbxml::ptree;

    // The shipped config.xml
    ptree config;
    cbxml::read_xml(std::string(CANNONBALL_RES) + "/config.xml", config);
    CHECK(config.get("data.rompath", "x") == "roms/");
    CHECK(config.get("video.widescreen", -1) == 1);
    CHECK(config.get("controls.analog.<xmlattr>.enabled", -1) >= 0);
    CHECK(config.get("no.such.value", 42) == 42);
    CHECK(!config.get_optional<int>("sound.custom_music.track99.<xmlattr>.enabled").has_value());

    // Write it, read it back: the same tree
    cbxml::write_xml("ptree_roundtrip.xml", config);
    ptree again;
    cbxml::read_xml("ptree_roundtrip.xml", again);
    CHECK(same(config, again));

    // Put and get, as Config::save and the hiscores do
    ptree pt;
    pt.put("score0.score", std::string("1a2b3c"));
    pt.put("score0.initial1", ".");
    pt.put("time_trial.score3", (uint16_t) 0x11D0);
    pt.put("controls.rumble", 0.75f);
    pt.put("controls.analog.<xmlattr>.enabled", 2);
    pt.put("text.escaped", std::string("a<b>&\"c\""));
    cbxml::write_xml("ptree_put.xml", pt);
    ptree read;
    cbxml::read_xml("ptree_put.xml", read);
    CHECK(read.get<std::string>("score0.score", "0") == "1a2b3c");
    CHECK(read.get("score0.initial1", "?")[0] == '.');
    CHECK(read.get("time_trial.score3", (uint16_t) 0) == 0x11D0);
    CHECK(read.get("controls.rumble", 0.0f) == 0.75f);
    CHECK(read.get("controls.analog.<xmlattr>.enabled", 0) == 2);
    CHECK(read.get("text.escaped", "") == "a<b>&\"c\"");

    // Boost's parser options the old code passed (trim_whitespace), comments, declarations, empty elements
    {
        FILE* f = std::fopen("ptree_misc.xml", "wb");
        std::fputs("<?xml version=\"1.0\"?>\n<!-- comment -->\n<a>\n  <b>  7 </b>\n  <!-- x -->\n"
                   "  <c enabled='1'/>\n  <d><![CDATA[<raw>]]></d>\n</a>\n", f);
        std::fclose(f);
        ptree m;
        cbxml::read_xml("ptree_misc.xml", m);
        CHECK(m.get("a.b", 0) == 7);
        CHECK(m.get("a.c.<xmlattr>.enabled", 0) == 1);
        CHECK(m.get("a.d", "") == "<raw>");
    }

    // A missing file throws, as Boost's did (Config::load catches it and keeps the defaults)
    bool threw = false;
    try { ptree none; cbxml::read_xml("no_such_file.xml", none); } catch (const std::exception&) { threw = true; }
    CHECK(threw);

    std::printf(failures ? "ptree: %d failures\n" : "ptree: ok\n", failures);
    return failures ? 1 : 0;
}
