#include "PresetFile.h"
#include <algorithm>
#include "PresetStore.h"
#include "platform/Text.h"

namespace micchain
{
namespace
{
constexpr int maxNodes = 100, maxDepth = 32, maxProperties = 100;
constexpr size_t maxText = 16 * 1024, maxAllText = 1024 * 1024; // one name or value, and all of them together
// JUCE's JSON reader takes quadratic time in the entries of one object; every entry needs a comma. 100 EQ nodes have about 12000.
constexpr auto maxCommas = 50000;
const juce::String formatName = "MicChain preset";
const juce::String systemPlugins = "/Library/Audio/Plug-Ins/";

juce::String homeDir() { return juce::File::getSpecialLocation(juce::File::userHomeDirectory).getFullPathName(); }
// What the file says about where a plugin is: an Audio Unit identifier, a place in a standard plug-in folder, or else only
// the file's name. Never a folder of the sender's own, however a system writes it.
juce::String exportedPath(const juce::String& file)
{
    if (file.startsWith("AudioUnit:") || file.startsWith(systemPlugins) || file.startsWith("~" + systemPlugins)) return file;
    if (file.startsWith(homeDir() + systemPlugins)) return "~" + file.substring(homeDir().length());
    return file.replaceCharacter('\\', '/').trimCharactersAtEnd("/").fromLastOccurrenceOf("/", false, false);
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

// What a plugin's state is made of, as juce::MemoryBlock::toBase64Encoding() writes it: nothing that XML would escape.
bool isBase64(const juce::String& text)
{
    const auto* chars = text.toRawUTF8();
    return chars[std::strspn(chars, ".+ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789")] == 0;
}

// Why one name or value is too much; nullptr if it is not. Adds it to `total`.
const char* excess(const juce::String& text, size_t& total)
{
    const auto size = text.getNumBytesAsUTF8();
    if (size > maxText) return "It has a name or a value longer than 16 KB.";
    if ((total += size) > maxAllText) return "It has more than 1 MB of text besides plugin settings.";
    if (text.contains("<!")) return "It has \"<!\" in a name or a value."; // how a description declares entities
    return nullptr;
}
// JUCE's XML code takes quadratic time in the escaped characters of one text, in the attributes of one element and in the
// entities of a description, and the app saves, draws and autosaves what a preset holds. So `v`, a tree as toVar() writes it,
// is checked before anything is made of it. Only a plugin's state may be long: base64 has nothing to escape.
const char* excessIn(const juce::var& v, size_t& total)
{
    const auto type = v["type"].toString();
    if (auto* why = excess(type, total)) return why;
    if (auto* properties = v["properties"].getDynamicObject())
    {
        if (properties->getProperties().size() > maxProperties) return "It has more than 100 values on one node or setting.";
        for (auto& p : properties->getProperties())
        {
            const auto name = p.name.toString(), value = p.value.toString();
            if (auto* why = excess(name, total)) return why;
            if (type == "Plugin" && name == "state" && isBase64(value)) continue;
            if (auto* why = excess(value, total)) return why;
        }
    }
    const auto children = v["children"];
    if (auto* all = children.getArray())
        for (auto& child : *all)
            if (auto* why = excessIn(child, total)) return why;
    return nullptr;
}

juce::String shortName(const juce::var& v)
{
    if (!v.isString()) return {};
    juce::String name;
    int length = 0; // counted here: the text can be millions of characters that are left out
    for (auto p = v.toString().getCharPointer(); !p.isEmpty() && length < 200;)
    {
        auto c = p.getAndAdvance();
        if (c == '\t' || c == '\n' || c == '\r') c = ' ';
        else if (platform::isInvisible(c)) continue; // it could make two names look the same
        name << c;
        ++length;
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

    size_t total = 0;
    if (const auto* why = excessIn(v["chain"], total)) return refused(why);
    const auto chain = toTree(v["chain"]);
    if (!chain.hasType("Chain")) return refused(damaged);
    if (chain.getNumChildren() > maxNodes) return refused("It has more than 100 nodes.");
    for (auto node : chain)
        if (!isNode(node)) return refused(damaged);
    juce::ValueTree root("MicChain"); // nothing else of the file: no devices
    root.setProperty("version", "1", nullptr);
    root.addChild(chain, -1, nullptr);
    if (hasDamagedPlugin(root)) return refused(damaged);
    // presets/<name>.xml must read back as this tree, e.g. XML takes a "base64:" attribute for binary data. The base64 states
    // are left out: they always do, and they are what can be large (quitting waits for a link that is being parsed).
    auto checked = root.createCopy();
    for (auto node : checked.getChildWithName("Chain"))
        if (auto plugin = node.getChildWithName("Plugin"); isBase64(plugin["state"].toString())) plugin.removeProperty("state", nullptr);
    const auto written = juce::parseXML(checked.createXml()->toString());
    if (written == nullptr || !juce::ValueTree::fromXml(*written).isEquivalentTo(checked)) return refused(damaged);
    return { shortName(v["name"]), {}, root };
}

ImportedPreset readPreset(juce::InputStream& in, const std::function<bool()>& cancelled)
{
    // Not readIntoMemoryBlock(): it stops at the length the server announced, which is not the length of a compressed answer.
    // All of it is asked for at once: JUCE keeps what has arrived from a server in one block and moves the rest of it on every
    // read, so with smaller reads a fast server stays ahead and that block grows without limit.
    juce::MemoryBlock data(maxPresetFileBytes + 1); // only the pages that are written to take memory
    size_t size = 0;
    while (size < data.getSize())
    {
        const int n = in.read(static_cast<char*>(data.getData()) + size, (int) (data.getSize() - size));
        if (n <= 0) break;
        size += (size_t) n;
    }
    if (cancelled && cancelled()) return refused("Loading it was stopped.");
    data.setSize(size);
    return presetFromJson(data);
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
        else name = node["typeId"].toString(); // no settings: the id is all there is
        // What will load, by the rule of makePluginFallback(): the first known plugin with this id. Named as this computer
        // names it, whatever the file says.
        const auto id = node["typeId"].toString();
        const auto* loads = std::find_if(types.begin(), types.end(), [&](auto& d) { return "plugin:" + d.createIdentifierString() == id; });
        if (loads != types.end()) name = loads->name;
        result.used.addIfNotAlreadyThere(name);
        if (loads == types.end()) result.missing.addIfNotAlreadyThere(name);
    }
    return result;
}
}
