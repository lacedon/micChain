#include "PresetFile.h"
#include <algorithm>
#include "PresetStore.h"

namespace micchain
{
namespace
{
constexpr int maxNodes = 100, maxDepth = 32;
// JUCE's JSON reader takes quadratic time in the entries of one object; every entry needs a comma. 100 EQ nodes have about 12000.
constexpr auto maxCommas = 50000;
const juce::String formatName = "MicChain preset";
const juce::String systemPlugins = "/Library/Audio/Plug-Ins/";

juce::String homeDir() { return juce::File::getSpecialLocation(juce::File::userHomeDirectory).getFullPathName(); }
// What the file says about where a plugin is: never a folder of the sender's own.
juce::String exportedPath(const juce::String& file)
{
    if (!file.startsWithChar('/') || file.startsWith(systemPlugins)) return file; // also: Audio Unit identifiers
    if (file.startsWith(homeDir() + systemPlugins)) return "~" + file.substring(homeDir().length());
    return file.fromLastOccurrenceOf("/", false, false);
}
bool isPlugin(const juce::ValueTree& node) { return node["typeId"].toString().startsWith("plugin:"); }
// Not a cut one, which JUCE would parse: writing it out again would hide the damage.
bool readDescription(const juce::ValueTree& plugin, juce::PluginDescription& d)
{
    const auto text = plugin["description"].toString();
    const auto xml = isCut(text) ? nullptr : juce::parseXML(text);
    return xml != nullptr && d.loadFromXml(*xml);
}
// The type id follows the description: PluginNode takes a state only if the two agree.
void describe(juce::ValueTree node, const juce::PluginDescription& d)
{
    node.getChild(0).setProperty("description", d.createXml()->toString(), nullptr);
    node.setProperty("typeId", "plugin:" + d.createIdentifierString(), nullptr);
}

juce::var toVar(const juce::ValueTree& t)
{
    auto* properties = new juce::DynamicObject();
    for (int i = 0; i < t.getNumProperties(); ++i)
        properties->setProperty(t.getPropertyName(i), t[t.getPropertyName(i)].toString());
    juce::Array<juce::var> children;
    for (auto child : t) children.add(toVar(child));
    auto* o = new juce::DynamicObject();
    o->setProperty("type", t.getType().toString());
    o->setProperty("properties", juce::var(properties));
    o->setProperty("children", children);
    return juce::var(o);
}

bool isName(const juce::String& s) { return juce::XmlElement::isValidXmlName(s); }
// Invalid if `v` is not a tree as toVar() writes it. No deeper than maxDepth: the caller has checked.
juce::ValueTree toTree(const juce::var& v)
{
    const auto type = v["type"];
    if (!type.isString() || !isName(type.toString())) return {};
    juce::ValueTree t(type.toString());
    if (const auto properties = v["properties"]; !properties.isVoid())
    {
        auto* o = properties.getDynamicObject();
        if (o == nullptr) return {};
        for (auto& p : o->getProperties())
        {
            if (!isName(p.name.toString()) || !p.value.isString()) return {};
            t.setProperty(p.name, p.value, nullptr);
        }
    }
    if (const auto children = v["children"]; !children.isVoid())
    {
        if (!children.isArray()) return {};
        for (auto& c : *children.getArray())
        {
            const auto child = toTree(c);
            if (!child.isValid()) return {};
            t.addChild(child, -1, nullptr);
        }
    }
    return t;
}

bool isWithinDepth(const juce::var& v, int depth)
{
    auto* o = v.getDynamicObject();
    auto* a = v.getArray();
    if (o == nullptr && a == nullptr) return true;
    if (++depth > maxDepth) return false;
    if (a != nullptr) return std::all_of(a->begin(), a->end(), [depth](const juce::var& x) { return isWithinDepth(x, depth); });
    for (auto& p : o->getProperties())
        if (!isWithinDepth(p.value, depth)) return false;
    return true;
}

// A node as toValueTree() writes it: at most one child, and for a plugin that child is its "Plugin" tree ("Placeholder" if it
// never had settings). Otherwise a part that nothing checks could be saved.
bool isNode(const juce::ValueTree& node)
{
    if (!node.hasType("Node") || node.getNumChildren() > 1) return false;
    const auto child = node.getChild(0);
    return !isPlugin(node) || !child.isValid() || child.hasType("Plugin") || (child.hasType("Placeholder") && child.getNumProperties() == 0);
}

juce::String shortName(const juce::var& v)
{
    if (!v.isString()) return {};
    juce::String name;
    for (auto p = v.toString().getCharPointer(); !p.isEmpty() && name.length() < 200;)
    {
        const auto c = p.getAndAdvance();
        name << (c < 32 || c == 127 ? (juce::juce_wchar) ' ' : c);
    }
    while (name.getNumBytesAsUTF8() > 200) name = name.dropLastCharacters(1); // the longest name that can be saved
    return name.trim();
}

ImportedPreset refused(const juce::String& why) { return { {}, why, {} }; }
}

juce::String presetToJson(const juce::String& name, const juce::ValueTree& root)
{
    auto chain = root.getChildWithName("Chain").createCopy();
    juce::Array<juce::var> plugins;
    juce::StringArray seen;
    for (auto node : chain)
    {
        juce::PluginDescription d;
        if (!node.getChild(0).hasType("Plugin") || !readDescription(node.getChild(0), d)) continue; // presetFromJson() refuses the latter
        d.fileOrIdentifier = exportedPath(d.fileOrIdentifier);
        describe(node, d);
        if (seen.contains(d.createIdentifierString())) continue;
        seen.add(d.createIdentifierString());
        auto* p = new juce::DynamicObject();
        p->setProperty("name", d.name);
        p->setProperty("manufacturer", d.manufacturerName);
        p->setProperty("format", d.pluginFormatName);
        p->setProperty("version", d.version);
        plugins.add(juce::var(p));
    }
    auto* o = new juce::DynamicObject();
    o->setProperty("format", formatName);
    o->setProperty("version", 1);
    o->setProperty("name", name);
    o->setProperty("plugins", plugins);
    o->setProperty("chain", toVar(chain));
    return juce::JSON::toString(juce::var(o), juce::JSON::FormatOptions().withEncoding(juce::JSON::Encoding::utf8)) + "\n";
}

ImportedPreset presetFromJson(const juce::MemoryBlock& bytes)
{
    const auto notPreset = "It is not a MicChain preset, or it is incomplete.";
    const auto tooMuch = "It has too much data for a preset.";
    const auto damaged = "It is damaged.";
    if (bytes.getSize() > maxPresetFileBytes) return refused("It is larger than 64 MB.");
    const auto* data = static_cast<const char*>(bytes.getData());
    auto size = bytes.getSize();
    if (size >= 3 && std::memcmp(data, "\xef\xbb\xbf", 3) == 0) { data += 3; size -= 3; }
    if (size == 0 || !juce::CharPointer_UTF8::isValidString(data, (int) size)) return refused(notPreset);
    if (std::count(data, data + size, ',') > maxCommas) return refused(tooMuch);
    juce::var v;
    if (juce::JSON::parse(juce::String::fromUTF8(data, (int) size), v).failed() || v.getDynamicObject() == nullptr) return refused(notPreset);
    if (!isWithinDepth(v, 0)) return refused(tooMuch);
    if (v["format"] != juce::var(formatName)) return refused(notPreset);
    const auto version = v["version"];
    if (!(version.isInt() || version.isInt64() || version.isDouble())) return refused(notPreset);
    if ((double) version > 1) return refused("It was saved by a newer version of MicChain.");
    if ((double) version != 1) return refused(notPreset);

    const auto chain = toTree(v["chain"]);
    if (!chain.hasType("Chain")) return refused(damaged);
    if (chain.getNumChildren() > maxNodes) return refused("It has more than 100 nodes.");
    for (auto node : chain)
        if (!isNode(node)) return refused(damaged);
    juce::ValueTree root("MicChain"); // nothing else of the file: no devices
    root.setProperty("version", "1", nullptr);
    root.addChild(chain, -1, nullptr);
    if (hasDamagedPlugin(root)) return refused(damaged);
    // presets/<name>.xml must read back as this tree, e.g. XML takes a "base64:" attribute for binary data
    const auto written = juce::parseXML(root.createXml()->toString());
    if (written == nullptr || !juce::ValueTree::fromXml(*written).isEquivalentTo(root)) return refused(damaged);
    return { shortName(v["name"]), {}, root };
}

ImportedPreset readPreset(juce::InputStream& in)
{
    // Not readIntoMemoryBlock(): it stops at the length the server announced, which is not the length of a compressed answer.
    juce::MemoryOutputStream data;
    char buffer[65536];
    while (data.getDataSize() <= maxPresetFileBytes)
    {
        const int n = in.read(buffer, (int) juce::jmin(sizeof(buffer), maxPresetFileBytes + 1 - data.getDataSize()));
        if (n <= 0) break;
        data.write(buffer, (size_t) n);
    }
    return presetFromJson(data.getMemoryBlock());
}

PresetPlugins matchPlugins(juce::ValueTree& root, const juce::KnownPluginList& known)
{
    PresetPlugins result;
    const auto types = known.getTypes();
    for (auto node : root.getChildWithName("Chain"))
    {
        if (!isPlugin(node)) continue;
        juce::PluginDescription saved;
        const juce::PluginDescription* local = nullptr;
        juce::String name;
        if (node.getChild(0).hasType("Plugin") && readDescription(node.getChild(0), saved))
        {
            if (saved.fileOrIdentifier.startsWith("~/")) saved.fileOrIdentifier = homeDir() + saved.fileOrIdentifier.substring(1);
            for (auto& d : types) // the same file first
                if (d.pluginFormatName == saved.pluginFormatName && d.uniqueId == saved.uniqueId && d.fileOrIdentifier == saved.fileOrIdentifier)
                {
                    local = &d;
                    break;
                }
            if (local == nullptr)
                for (auto& d : types)
                    if (d.pluginFormatName == saved.pluginFormatName && d.uniqueId == saved.uniqueId && d.name == saved.name)
                    {
                        local = &d;
                        break;
                    }
            describe(node, local != nullptr ? *local : saved);
            name = saved.name;
        }
        else // no settings: the id is all there is, and only the user's own list can make a plugin of it
        {
            const auto id = node["typeId"].toString();
            for (auto& d : types)
                if ("plugin:" + d.createIdentifierString() == id)
                {
                    local = &d;
                    break;
                }
            name = local != nullptr ? local->name : id;
        }
        result.used.addIfNotAlreadyThere(name);
        if (local == nullptr) result.missing.addIfNotAlreadyThere(name);
    }
    return result;
}
}
