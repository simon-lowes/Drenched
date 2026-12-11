#include "RigState.h"

#include <juce_core/juce_core.h>

#include <cmath>
#include <optional>

namespace drenched::rig
{

namespace
{
    namespace P
    {
        const juce::Identifier version { "version" }, rev { "rev" };
        const juce::Identifier id { "id" }, name { "name" }, role { "role" }, slot { "slot" }, closeFar { "closeFar" };
        const juce::Identifier output { "output" };
        const juce::Identifier group { "group" }, anchor { "anchor" }, x { "x" }, y { "y" }, z { "z" }, position { "position" };
        const juce::Identifier az { "az" }, el { "el" }, pattern { "pattern" }, pan { "pan" }, profile { "profile" };
        const juce::Identifier delay { "delay" }, polarity { "polarity" }, solo { "solo" };
    }

    const juce::StringArray roles { "close", "tree", "outrigger", "surround", "room", "custom" };
    const juce::StringArray sides { "close", "far", "neutral" };
    const juce::StringArray outputs { "main", "own" };

    /** Why an op failed; thrown inside apply() and turned into the ack. */
    struct Failure
    {
        juce::String code, message, fix;
    };

    [[noreturn]] void fail (const char* code, juce::String message, juce::String fix = {})
    {
        throw Failure { code, std::move (message), std::move (fix) };
    }

    bool validId (const juce::String& id)
    {
        if (id.isEmpty() || id.length() > 24)
            return false;

        for (int i = 0; i < id.length(); ++i)
        {
            const auto c = id[i];
            const auto alnum = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9');

            if (! alnum && (i == 0 || c != '-'))
                return false;
        }

        return true;
    }

    juce::String idOf (const juce::var& v, const char* what)
    {
        if (! v.isString() || ! validId (v.toString()))
            fail ("BAD_PAYLOAD", juce::String (what) + " needs an id of lower-case letters, digits and dashes.");

        return v.toString();
    }

    /** Plain text, 40 characters at most, no control characters. */
    juce::String plainText (const juce::var& v)
    {
        if (! v.isString())
            fail ("BAD_PAYLOAD", "A name must be text.");

        juce::String out;

        for (const auto c : v.toString())
            if (c >= 0x20 && c != 0x7f)
                out += juce::String::charToString (c);

        return out.substring (0, 40);
    }

    double numberOf (const juce::var& v, const char* what)
    {
        if (! (v.isInt() || v.isInt64() || v.isDouble()))
            fail ("BAD_PAYLOAD", juce::String (what) + " must be a number.");

        const auto d = static_cast<double> (v);

        if (! std::isfinite (d))
            fail ("BAD_PAYLOAD", juce::String (what) + " must be a finite number.");

        return d;
    }

    bool boolOf (const juce::var& v, const char* what)
    {
        if (! v.isBool())
            fail ("BAD_PAYLOAD", juce::String (what) + " must be true or false.");

        return static_cast<bool> (v);
    }

    /** Applies ops to a copy of the rig, noting ids whose values it brought into range. */
    class Editor
    {
    public:
        Editor (juce::ValueTree rigToEdit, juce::StringArray& clampedIds) : work (std::move (rigToEdit)), clamped (clampedIds) {}

        void run (const juce::var& op)
        {
            if (! op.isObject())
                fail ("BAD_PAYLOAD", "Each op must be an object.");

            const auto name = op["op"].toString();

            if (name == "add")                  add (op);
            else if (name == "set")             set (op);
            else if (name == "move")            move (op);
            else if (name == "remove")          remove (op);
            else if (name == "assignGroup")     assign (op);
            else if (name == "dragBegin" || name == "dragEnd") {} // the page coalesces moves itself; nothing to keep
            else fail ("BAD_PAYLOAD", "This version of Drenched can't do \"" + name.substring (0, 24) + "\" to a rig.");
        }

        bool changed = false;

    private:
        juce::ValueTree find (const juce::String& id) const
        {
            for (const auto& child : work)
                if (child.getProperty (P::id).toString() == id)
                    return child;

            return {};
        }

        int count (const juce::Identifier& type) const
        {
            auto n = 0;

            for (const auto& child : work)
                n += child.hasType (type) ? 1 : 0;

            return n;
        }

        double clamp (double value, double lo, double hi, const juce::String& id)
        {
            const auto c = juce::jlimit (lo, hi, value);

            if (c != value)
                clamped.addIfNotAlreadyThere (id);

            return c;
        }

        void add (const juce::var& op)
        {
            if (op.hasProperty ("group"))
                addGroup (op["group"]);
            else if (op.hasProperty ("mic"))
                addMic (op["mic"]);
            else if (op.hasProperty ("array"))
                fail ("BAD_PAYLOAD", "Mic arrays come in a later version of Drenched.");
            else
                fail ("BAD_PAYLOAD", "Add needs a group or a mic.");
        }

        void claim (const juce::String& id)
        {
            if (find (id).isValid())
                fail ("ID_TAKEN", "Something in the rig already has the id \"" + id + "\".");
        }

        void addGroup (const juce::var& spec)
        {
            if (! spec.isObject())
                fail ("BAD_PAYLOAD", "A group must be an object.");

            const auto id = idOf (spec["id"], "A group");
            claim (id);

            if (count (group) >= maxGroups)
                fail ("LIMIT", "A rig holds up to " + juce::String (maxGroups) + " groups.");

            juce::ValueTree g (group);
            g.setProperty (P::id, id, nullptr);
            g.setProperty (P::name, spec.hasProperty ("name") ? plainText (spec["name"]) : juce::String (id), nullptr);
            g.setProperty (P::role, spec.hasProperty ("role") ? roleOf (spec["role"]) : juce::String ("custom"), nullptr);
            g.setProperty (P::closeFar, spec.hasProperty ("closeFar") ? sideOf (spec["closeFar"]) : juce::String ("neutral"), nullptr);
            g.setProperty (P::slot, -1, nullptr);

            // Only a group that plays on its own output says so: the rest play in the main
            // mix, as every group did before there was a choice.
            if (spec.hasProperty ("output") && outputOf (spec["output"]) == "own")
                g.setProperty (P::output, "own", nullptr);

            work.appendChild (g, nullptr);

            if (spec.hasProperty ("slot"))
                setSlot (g, spec["slot"]);

            changed = true;
        }

        juce::String outputOf (const juce::var& v)
        {
            if (! outputs.contains (v.toString()))
                fail ("BAD_PAYLOAD", "A group's output must be main or own.");

            return v.toString();
        }

        juce::String roleOf (const juce::var& v)
        {
            if (! roles.contains (v.toString()))
                fail ("BAD_PAYLOAD", "A group's role must be one of " + roles.joinIntoString (", ") + ".");

            return v.toString();
        }

        juce::String sideOf (const juce::var& v)
        {
            if (! sides.contains (v.toString()))
                fail ("BAD_PAYLOAD", "Close/Far must be close, far or neutral.");

            return v.toString();
        }

        void setSlot (juce::ValueTree& g, const juce::var& v)
        {
            auto slot = -1;

            if (! v.isVoid() && ! v.isUndefined())
            {
                const auto n = numberOf (v, "A slot");

                if (n != std::floor (n) || n < 1 || n > micGroupSlots)
                    fail ("BAD_PAYLOAD", "A slot must be 1 to " + juce::String (micGroupSlots) + ", or null.");

                slot = static_cast<int> (n) - 1;
            }

            // A lane plays one group: the group it is given to takes it from any other.
            if (slot >= 0)
                for (auto other : work)
                    if (other.hasType (group) && other != g && static_cast<int> (other.getProperty (P::slot, -1)) == slot)
                        other.setProperty (P::slot, -1, nullptr);

            g.setProperty (P::slot, slot, nullptr);
            changed = true;
        }

        void addMic (const juce::var& spec)
        {
            if (! spec.isObject())
                fail ("BAD_PAYLOAD", "A mic must be an object.");

            const auto id = idOf (spec["id"], "A mic");
            claim (id);

            if (count (mic) >= maxMics)
                fail ("LIMIT", "A rig holds up to " + juce::String (maxMics) + " mics.");

            juce::ValueTree m (mic);
            m.setProperty (P::id, id, nullptr);
            m.setProperty (P::anchor, "main", nullptr);
            m.setProperty (P::az, 0.0, nullptr);
            m.setProperty (P::el, 0.0, nullptr);
            m.setProperty (P::pattern, 0.5, nullptr);
            m.setProperty (P::pan, 0.0, nullptr);
            m.setProperty (P::profile, "pattern", nullptr);
            m.setProperty (P::delay, 0.0, nullptr);
            m.setProperty (P::polarity, false, nullptr);
            m.setProperty (P::solo, false, nullptr);

            if (! spec.hasProperty ("group"))
                fail ("BAD_PAYLOAD", "A mic needs a group.");

            setMicFields (m, spec);

            if (spec.hasProperty ("anchor"))
                setAnchor (m, spec["anchor"]);

            if (spec.hasProperty ("aim"))
                setAim (m, spec["aim"]);

            work.appendChild (m, nullptr);
            changed = true;
        }

        void setMicFields (juce::ValueTree& m, const juce::var& fields)
        {
            const auto id = m.getProperty (P::id).toString();

            if (fields.hasProperty ("group"))
            {
                const auto g = find (idOf (fields["group"], "A mic's group"));

                if (! g.hasType (group))
                    fail ("UNKNOWN_ID", "There is no group \"" + fields["group"].toString() + "\" in the rig.");

                m.setProperty (P::group, g.getProperty (P::id), nullptr);
            }

            if (fields.hasProperty ("pattern"))  m.setProperty (P::pattern, clamp (numberOf (fields["pattern"], "A pattern"), 0.0, 1.0, id), nullptr);
            if (fields.hasProperty ("pan"))      m.setProperty (P::pan, clamp (numberOf (fields["pan"], "A pan"), -1.0, 1.0, id), nullptr);
            if (fields.hasProperty ("delayMs"))  m.setProperty (P::delay, clamp (numberOf (fields["delayMs"], "A delay"), 0.0, 50.0, id), nullptr);
            if (fields.hasProperty ("polarity")) m.setProperty (P::polarity, boolOf (fields["polarity"], "Polarity"), nullptr);
            if (fields.hasProperty ("solo"))     m.setProperty (P::solo, boolOf (fields["solo"], "Solo"), nullptr);
            if (fields.hasProperty ("name"))     m.setProperty (P::name, plainText (fields["name"]), nullptr);
            if (fields.hasProperty ("profile"))  m.setProperty (P::profile, idOf (fields["profile"], "A profile"), nullptr);
        }

        void setAnchor (juce::ValueTree& m, const juce::var& anchor)
        {
            const auto id = m.getProperty (P::id).toString();

            if (anchor.hasProperty ("free"))
            {
                const auto& free = anchor["free"];
                m.setProperty (P::anchor, "free", nullptr);
                m.setProperty (P::x, clamp (numberOf (free["x"], "x"), 0.0, 400.0, id), nullptr);
                m.setProperty (P::y, clamp (numberOf (free["y"], "y"), 0.0, 400.0, id), nullptr);
                m.setProperty (P::z, clamp (numberOf (free["z"], "z"), 0.0, 120.0, id), nullptr);
                m.removeProperty (P::position, nullptr);
            }
            else if (anchor.hasProperty ("main"))
            {
                m.setProperty (P::anchor, "main", nullptr);
            }
            else if (anchor.hasProperty ("capture"))
            {
                m.setProperty (P::anchor, "capture", nullptr);
                m.setProperty (P::position, idOf (anchor["capture"]["positionId"], "A capture position"), nullptr);
            }
            else
            {
                fail ("BAD_PAYLOAD", "An anchor must be free, main or capture.");
            }
        }

        void setAim (juce::ValueTree& m, const juce::var& aim)
        {
            const auto id = m.getProperty (P::id).toString();

            if (aim.hasProperty ("az"))
            {
                // Any angle is a direction: wrapped, not clamped.
                auto az = std::fmod (numberOf (aim["az"], "An azimuth") + 180.0, 360.0);
                az = (az < 0.0 ? az + 360.0 : az) - 180.0;
                m.setProperty (P::az, az == -180.0 ? 180.0 : az, nullptr);
            }

            if (aim.hasProperty ("el"))
                m.setProperty (P::el, clamp (numberOf (aim["el"], "An elevation"), -90.0, 90.0, id), nullptr);
        }

        juce::ValueTree target (const juce::var& op)
        {
            const auto id = idOf (op["id"], "The op");
            auto t = find (id);

            if (! t.isValid())
                fail ("UNKNOWN_ID", "There is nothing called \"" + id + "\" in the rig.");

            return t;
        }

        void set (const juce::var& op)
        {
            auto t = target (op);
            const auto& fields = op["fields"];

            if (! fields.isObject())
                fail ("BAD_PAYLOAD", "Set needs fields.");

            if (t.hasType (mic))
            {
                setMicFields (t, fields);
            }
            else
            {
                if (fields.hasProperty ("name"))     t.setProperty (P::name, plainText (fields["name"]), nullptr);
                if (fields.hasProperty ("role"))     t.setProperty (P::role, roleOf (fields["role"]), nullptr);
                if (fields.hasProperty ("closeFar")) t.setProperty (P::closeFar, sideOf (fields["closeFar"]), nullptr);

                if (fields.hasProperty ("output"))
                {
                    if (outputOf (fields["output"]) == "own")
                        t.setProperty (P::output, "own", nullptr);
                    else
                        t.removeProperty (P::output, nullptr);
                }
            }

            changed = true;
        }

        void move (const juce::var& op)
        {
            auto t = target (op);

            if (! t.hasType (mic))
                fail ("BAD_PAYLOAD", "Only a mic can be moved.");

            if (op.hasProperty ("anchor"))
                setAnchor (t, op["anchor"]);

            if (op.hasProperty ("aim"))
                setAim (t, op["aim"]);

            changed = true;
        }

        void remove (const juce::var& op)
        {
            auto t = target (op);

            // A group takes its mics with it; its lane falls silent.
            if (t.hasType (group))
                for (int i = work.getNumChildren(); --i >= 0;)
                    if (work.getChild (i).hasType (mic) && work.getChild (i).getProperty (P::group) == t.getProperty (P::id))
                        work.removeChild (i, nullptr);

            work.removeChild (t, nullptr);
            changed = true;
        }

        void assign (const juce::var& op)
        {
            auto g = find (idOf (op["group"], "The group"));

            if (! g.hasType (group))
                fail ("UNKNOWN_ID", "There is no group \"" + op["group"].toString() + "\" in the rig.");

            setSlot (g, op["slot"]);
        }

        juce::ValueTree work;
        juce::StringArray& clamped;
    };
}

juce::var Ack::toVar() const
{
    auto object = std::make_unique<juce::DynamicObject>();
    object->setProperty ("seq", seq);
    object->setProperty ("ok", ok);
    object->setProperty ("rev", rev);

    juce::Array<juce::var> ids;

    for (const auto& id : clamped)
        ids.add (id);

    object->setProperty ("clamped", ids);

    if (! ok)
    {
        auto problem = std::make_unique<juce::DynamicObject>();
        problem->setProperty ("code", code);
        problem->setProperty ("message", message);

        if (fix.isNotEmpty())
            problem->setProperty ("fix", fix);

        if (at >= 0)
            problem->setProperty ("at", at);

        object->setProperty ("problem", juce::var (problem.release()));
    }

    return juce::var (object.release());
}

bool exists (const juce::ValueTree& ui)
{
    return ui.getChildWithName (tree).isValid();
}

bool readable (const juce::ValueTree& ui)
{
    const auto r = ui.getChildWithName (tree);
    return ! r.isValid() || static_cast<int> (r.getProperty (P::version, version)) <= version;
}

Ack apply (juce::ValueTree& ui, const juce::var& message)
{
    Ack ack;
    const auto existing = ui.getChildWithName (tree);
    ack.rev = existing.isValid() ? static_cast<juce::int64> (existing.getProperty (P::rev, 0)) : 0;

    try
    {
        if (! message.isObject())
            fail ("BAD_PAYLOAD", "A rig message must be an object.");

        const auto seq = message["seq"];

        if (seq.isInt() || seq.isInt64() || seq.isDouble())
            ack.seq = static_cast<int> (juce::jlimit (0.0, 2147483647.0, static_cast<double> (seq)));

        if (juce::JSON::toString (message, true).getNumBytesAsUTF8() > static_cast<size_t> (maxMessageBytes))
            fail ("TOO_LARGE", "A rig message holds up to 64 KB.", "Send it in smaller parts.");

        const auto* ops = message["ops"].getArray();

        if (ops == nullptr || ops->isEmpty())
            fail ("BAD_PAYLOAD", "A rig message needs ops.");

        if (ops->size() > maxOps)
            fail ("TOO_LARGE", "A rig message holds up to " + juce::String (maxOps) + " ops.", "Send it in smaller parts.");

        if (existing.isValid() && ! readable (ui))
            fail ("CONFLICT", "This rig was made by a newer version of Drenched.", "Open the session there to change its mics.");

        auto work = existing.isValid() ? existing.createCopy() : juce::ValueTree (tree);
        Editor editor (work, ack.clamped);

        for (int i = 0; i < ops->size(); ++i)
        {
            try
            {
                editor.run (ops->getReference (i));
            }
            catch (Failure&)
            {
                ack.at = i;
                throw;
            }
        }

        if (editor.changed)
        {
            work.setProperty (P::version, version, nullptr);
            work.setProperty (P::rev, ack.rev + 1, nullptr);

            if (existing.isValid())
                ui.removeChild (existing, nullptr);

            ui.appendChild (work, nullptr);
            ack.rev += 1;
        }

        ack.ok = true;
    }
    catch (const Failure& f)
    {
        ack.ok = false;
        ack.code = f.code;
        ack.message = f.message;
        ack.fix = f.fix;
        ack.clamped.clear();
    }

    return ack;
}

juce::var snapshot (const juce::ValueTree& ui)
{
    const auto r = ui.getChildWithName (tree);

    if (! r.isValid())
        return {};

    juce::Array<juce::var> groups, mics;

    for (const auto& child : r)
    {
        auto o = std::make_unique<juce::DynamicObject>();
        o->setProperty ("id", child.getProperty (P::id).toString());

        if (child.hasType (group))
        {
            const auto slot = static_cast<int> (child.getProperty (P::slot, -1));
            o->setProperty ("name", child.getProperty (P::name).toString());
            o->setProperty ("role", child.getProperty (P::role, "custom").toString());
            o->setProperty ("slot", slot >= 0 ? juce::var (slot + 1) : juce::var());
            o->setProperty ("closeFar", child.getProperty (P::closeFar, "neutral").toString());
            o->setProperty ("output", child.getProperty (P::output, "main").toString() == "own" ? "own" : "main");
            groups.add (juce::var (o.release()));
        }
        else if (child.hasType (mic))
        {
            auto anchor = std::make_unique<juce::DynamicObject>();
            const auto kind = child.getProperty (P::anchor, "main").toString();

            if (kind == "free")
            {
                auto where = std::make_unique<juce::DynamicObject>();
                where->setProperty ("x", child.getProperty (P::x, 0.0));
                where->setProperty ("y", child.getProperty (P::y, 0.0));
                where->setProperty ("z", child.getProperty (P::z, 0.0));
                anchor->setProperty ("free", juce::var (where.release()));
            }
            else if (kind == "capture")
            {
                auto where = std::make_unique<juce::DynamicObject>();
                where->setProperty ("positionId", child.getProperty (P::position).toString());
                anchor->setProperty ("capture", juce::var (where.release()));
            }
            else
            {
                anchor->setProperty ("main", true);
            }

            auto aim = std::make_unique<juce::DynamicObject>();
            aim->setProperty ("az", child.getProperty (P::az, 0.0));
            aim->setProperty ("el", child.getProperty (P::el, 0.0));

            o->setProperty ("group", child.getProperty (P::group).toString());
            o->setProperty ("anchor", juce::var (anchor.release()));
            o->setProperty ("aim", juce::var (aim.release()));
            o->setProperty ("pattern", child.getProperty (P::pattern, 0.5));
            o->setProperty ("pan", child.getProperty (P::pan, 0.0));
            o->setProperty ("profile", child.getProperty (P::profile, "pattern").toString());
            o->setProperty ("delayMs", child.getProperty (P::delay, 0.0));
            o->setProperty ("polarity", static_cast<bool> (child.getProperty (P::polarity, false)));
            o->setProperty ("solo", static_cast<bool> (child.getProperty (P::solo, false)));

            if (child.hasProperty (P::name))
                o->setProperty ("name", child.getProperty (P::name).toString());

            mics.add (juce::var (o.release()));
        }
    }

    auto object = std::make_unique<juce::DynamicObject>();
    object->setProperty ("version", static_cast<int> (r.getProperty (P::version, version)));
    object->setProperty ("rev", static_cast<juce::int64> (r.getProperty (P::rev, 0)));
    object->setProperty ("groups", groups);
    object->setProperty ("mics", mics);
    object->setProperty ("arrays", juce::Array<juce::var>());
    return juce::var (object.release());
}

std::vector<VirtualMic> micsOf (const juce::ValueTree& ui)
{
    std::vector<VirtualMic> out;
    const auto r = ui.getChildWithName (tree);

    if (! r.isValid() || ! readable (ui))
        return out;

    auto anySolo = false;

    for (const auto& child : r)
        anySolo = anySolo || (child.hasType (mic) && static_cast<bool> (child.getProperty (P::solo, false)));

    const auto finite = [] (const juce::var& v, double fallback)
    {
        const auto d = static_cast<double> (v);
        return static_cast<float> (std::isfinite (d) ? d : fallback);
    };

    for (const auto& child : r)
    {
        if (! child.hasType (mic) || (anySolo && ! static_cast<bool> (child.getProperty (P::solo, false))))
            continue;

        if (out.size() >= static_cast<size_t> (maxMics))
            break;

        const auto g = r.getChildWithProperty (P::id, child.getProperty (P::group));

        if (! g.hasType (group))
            continue; // a mic whose group is gone plays nowhere

        VirtualMic m;
        const auto kind = child.getProperty (P::anchor, "main").toString();
        m.onMain = kind != "free"; // a capture position plays where the main pair stands in a modelled room
        m.position = { finite (child.getProperty (P::x, 0.0), 0.0), finite (child.getProperty (P::y, 0.0), 0.0),
                       finite (child.getProperty (P::z, 0.0), 0.0) };
        m.azimuthDegrees = finite (child.getProperty (P::az, 0.0), 0.0);
        m.elevationDegrees = finite (child.getProperty (P::el, 0.0), 0.0);
        m.pattern = finite (child.getProperty (P::pattern, 0.5), 0.5);
        m.pan = finite (child.getProperty (P::pan, 0.0), 0.0);
        m.delayMs = finite (child.getProperty (P::delay, 0.0), 0.0);
        m.invert = static_cast<bool> (child.getProperty (P::polarity, false));
        m.slot = juce::jlimit (-1, micGroupSlots - 1, static_cast<int> (g.getProperty (P::slot, -1)));
        m.seed = micSeed (child.getProperty (P::id).toString().toStdString());
        out.push_back (m);
    }

    return out;
}

std::array<Lane, micGroupSlots> lanesOf (const juce::ValueTree& ui)
{
    std::array<Lane, micGroupSlots> lanes {};
    const auto mics = micsOf (ui);
    const auto r = ui.getChildWithName (tree);

    for (const auto& m : mics)
        if (m.slot >= 0)
            lanes[static_cast<size_t> (m.slot)].used = true;

    for (const auto& child : r)
    {
        if (! child.hasType (group))
            continue;

        if (const auto slot = static_cast<int> (child.getProperty (P::slot, -1)); slot >= 0 && slot < micGroupSlots)
        {
            const auto side = child.getProperty (P::closeFar, "neutral").toString();
            lanes[static_cast<size_t> (slot)].side = side == "close" ? -1 : side == "far" ? 1 : 0;
            lanes[static_cast<size_t> (slot)].ownOutput = child.getProperty (P::output, "main").toString() == "own";
        }
    }

    return lanes;
}

float laneGain (float levelDb, bool muted, float closeFar, int side) noexcept
{
    if (muted || ! std::isfinite (levelDb) || levelDb <= -60.0f)
        return 0.0f;

    auto gain = std::pow (10.0f, std::min (levelDb, 12.0f) / 20.0f);
    const auto lean = std::isfinite (closeFar) ? juce::jlimit (-100.0f, 100.0f, closeFar) / 100.0f : 0.0f;

    // Towards far turns the close groups down, towards close the far ones.
    if (side < 0 && lean > 0.0f)
        gain *= 1.0f - lean;
    else if (side > 0 && lean < 0.0f)
        gain *= 1.0f + lean;

    return gain;
}

juce::StringArray errorCodes()
{
    return { "BAD_PAYLOAD", "TOO_LARGE", "UNKNOWN_ID", "ID_TAKEN", "LIMIT", "CONFLICT" };
}

juce::StringArray opNames()
{
    return { "add", "set", "move", "remove", "assignGroup", "dragBegin", "dragEnd" };
}

} // namespace drenched::rig
