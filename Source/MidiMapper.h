#pragma once

#include "Common.h"
#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <tuple>
#include <vector>

//==============================================================================
/**
    Asignacion de controles MIDI al estilo Resolume Arena: se activa el modo MIDI,
    se pulsa un control de la pantalla (se ilumina) y se mueve el potenciometro o
    se pulsa el pad del controlador (Akai APC, MPK, LPD8, MIDImix...) al que se
    quiere asignar. Un clic derecho sobre un control asignado quita la asignacion.

    Cada control se identifica con un texto ("strip:3:in", "page:1", "sel:mute"...).
    Las asignaciones son globales y se guardan solas.
*/
class MidiMapper : public juce::MidiInputCallback
{
public:
    struct Listener
    {
        virtual ~Listener() = default;
        /** Se llama en el hilo de interfaz. "isNote" es true para teclas / pads. */
        virtual void midiControl (const juce::String& controlId, float value01, bool isNote) = 0;
    };

    struct Binding { int channel = 1; int type = 0; int number = 0; juce::String id; };   // type: 0 = CC, 1 = nota

    enum class Status { none, mapped, armed };

    explicit MidiMapper (Listener& l) : listener (l) {}
    ~MidiMapper() override                         { alive->store (false); }

    //==============================================================================
    void setLearnMode (bool shouldLearn)
    {
        learnMode.store (shouldLearn);

        if (! shouldLearn)
        {
            const juce::ScopedLock sl (lock);
            armedId = {};
        }

        notifyChanged();
    }

    bool isLearnMode() const noexcept              { return learnMode.load(); }

    /** El usuario ha elegido un control en pantalla: se espera el siguiente mensaje MIDI. */
    void arm (const juce::String& controlId)
    {
        {
            const juce::ScopedLock sl (lock);
            armedId = (armedId == controlId) ? juce::String() : controlId;
        }

        notifyChanged();
    }

    juce::String getArmed() const
    {
        const juce::ScopedLock sl (lock);
        return armedId;
    }

    Status getStatus (const juce::String& id) const
    {
        const juce::ScopedLock sl (lock);

        if (armedId.isNotEmpty() && armedId == id)
            return Status::armed;

        for (const auto& b : bindings)
            if (b.second == id)
                return Status::mapped;

        return Status::none;
    }

    /** Cuantas asignaciones empiezan por este texto (para casillas de plugin con varias). */
    int countWithPrefix (const juce::String& prefix) const
    {
        const juce::ScopedLock sl (lock);
        int n = 0;

        for (const auto& b : bindings)
            if (b.second.startsWith (prefix))
                ++n;

        return n;
    }

    bool isArmedWithPrefix (const juce::String& prefix) const
    {
        const juce::ScopedLock sl (lock);
        return armedId.isNotEmpty() && armedId.startsWith (prefix);
    }

    juce::String getBindingText (const juce::String& id) const
    {
        const juce::ScopedLock sl (lock);

        for (const auto& b : bindings)
            if (b.second == id)
                return describe (b.first);

        return {};
    }

    void clearBinding (const juce::String& id)
    {
        {
            const juce::ScopedLock sl (lock);

            for (auto it = bindings.begin(); it != bindings.end();)
                it = (it->second == id) ? bindings.erase (it) : std::next (it);
        }

        notifyChanged();
    }

    void clearBindingsWithPrefix (const juce::String& prefix)
    {
        {
            const juce::ScopedLock sl (lock);

            for (auto it = bindings.begin(); it != bindings.end();)
                it = it->second.startsWith (prefix) ? bindings.erase (it) : std::next (it);
        }

        notifyChanged();
    }

    void clearAll()
    {
        {
            const juce::ScopedLock sl (lock);
            bindings.clear();
            armedId = {};
        }

        notifyChanged();
    }

    int getNumBindings() const
    {
        const juce::ScopedLock sl (lock);
        return (int) bindings.size();
    }

    std::vector<Binding> getBindings() const
    {
        const juce::ScopedLock sl (lock);
        std::vector<Binding> out;

        for (const auto& b : bindings)
            out.push_back ({ std::get<0> (b.first), std::get<1> (b.first), std::get<2> (b.first), b.second });

        return out;
    }

    //==============================================================================
    void save (const juce::File& file) const
    {
        juce::XmlElement root ("MIDIMAP");

        {
            const juce::ScopedLock sl (lock);

            for (const auto& b : bindings)
            {
                auto* e = root.createNewChildElement ("ASIGNACION");
                e->setAttribute ("id", b.second);
                e->setAttribute ("canal", std::get<0> (b.first));
                e->setAttribute ("tipo", std::get<1> (b.first));
                e->setAttribute ("numero", std::get<2> (b.first));
            }
        }

        root.writeTo (file);
    }

    void load (const juce::File& file)
    {
        auto xml = juce::XmlDocument::parse (file);

        if (xml == nullptr || xml->getTagName() != "MIDIMAP")
            return;

        {
            const juce::ScopedLock sl (lock);
            bindings.clear();

            for (auto* e : xml->getChildWithTagNameIterator ("ASIGNACION"))
                bindings[Key (e->getIntAttribute ("canal"), e->getIntAttribute ("tipo"), e->getIntAttribute ("numero"))]
                    = e->getStringAttribute ("id");
        }

        notifyChanged();
    }

    //==============================================================================
    /** Se avisa (en el hilo de interfaz) cuando cambia algo: asignacion nueva, borrado... */
    std::function<void()> onChange;
    /** Ultimo mensaje MIDI recibido, para mostrarlo en pantalla (hilo de interfaz). */
    std::function<void (const juce::String&)> onActivity;

    void handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage& m) override
    {
        Key key;
        float value = 0.0f;
        bool isNote = false;

        if (m.isController())
        {
            key = Key (m.getChannel(), 0, m.getControllerNumber());
            value = (float) m.getControllerValue() / 127.0f;
        }
        else if (m.isNoteOn())
        {
            key = Key (m.getChannel(), 1, m.getNoteNumber());
            value = 1.0f;
            isNote = true;
        }
        else
        {
            return;
        }

        juce::String target;
        bool learned = false;
        const auto text = describe (key);

        {
            const juce::ScopedLock sl (lock);

            if (learnMode.load())
            {
                // En modo MIDI los mensajes no accionan nada: solo sirven para asignar.
                if (armedId.isNotEmpty())
                {
                    for (auto it = bindings.begin(); it != bindings.end();)
                        it = (it->second == armedId || it->first == key) ? bindings.erase (it) : std::next (it);

                    bindings[key] = armedId;
                    armedId = {};
                    learned = true;
                }
            }
            else
            {
                const auto it = bindings.find (key);

                if (it != bindings.end())
                    target = it->second;
            }
        }

        auto flag = alive;

        juce::MessageManager::callAsync ([this, flag, learned, target, value, isNote, text]
        {
            if (! flag->load())
                return;

            if (onActivity)
                onActivity (text);

            if (learned && onChange)
                onChange();

            if (target.isNotEmpty())
                listener.midiControl (target, value, isNote);
        });
    }

private:
    using Key = std::tuple<int, int, int>;     // canal, tipo (0 = CC, 1 = nota), numero

    juce::String describe (const Key& k) const
    {
        return (std::get<1> (k) == 0 ? "CC " : "Nota ") + juce::String (std::get<2> (k))
               + "  (canal " + juce::String (std::get<0> (k)) + ")";
    }

    void notifyChanged()
    {
        auto flag = alive;

        juce::MessageManager::callAsync ([this, flag]
        {
            if (flag->load() && onChange)
                onChange();
        });
    }

    Listener& listener;
    std::map<Key, juce::String> bindings;
    juce::String armedId;
    std::atomic<bool> learnMode { false };
    mutable juce::CriticalSection lock;
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MidiMapper)
};

//==============================================================================
/**
    Capa transparente que se pone encima de toda la ventana en modo MIDI: ilumina
    todos los controles asignables (amarillo = libre, verde = asignado, rojo
    parpadeante = esperando el mensaje MIDI) y recoge los clics para asignarlos.
*/
class MidiLearnOverlay : public juce::Component,
                         private juce::Timer
{
public:
    struct Target
    {
        juce::String id;                       // lo que se asigna al hacer clic
        juce::Component* component = nullptr;
        juce::String statusPrefix;             // si no esta vacio: "asignado" si hay asignaciones con este prefijo
    };

    using TargetProvider = std::function<std::vector<Target>()>;
    /** Devuelve true si el clic ya lo ha gestionado quien llama (por ejemplo, para mostrar un menu). */
    using ClickHandler = std::function<bool (const juce::String& id, bool rightClick)>;

    MidiLearnOverlay (MidiMapper& m, TargetProvider provider, ClickHandler handler)
        : mapper (m), getTargets (std::move (provider)), onClickTarget (std::move (handler))
    {
        setInterceptsMouseClicks (true, false);
    }

    /** Un componente (el boton MIDI) que debe seguir siendo pulsable por debajo de la capa. */
    void setExcluded (juce::Component* c)      { excluded = c; }

    bool hitTest (int x, int y) override
    {
        return excluded == nullptr || ! excluded->getBounds().contains (x, y);
    }

    void visibilityChanged() override
    {
        if (isVisible())
            startTimerHz (4);
        else
            stopTimer();
    }

    void paint (juce::Graphics& g) override
    {
        blink = ! blink;
        g.setFont (juce::FontOptions (10.0f, juce::Font::bold));

        for (const auto& t : getTargets())
        {
            if (t.component == nullptr || ! t.component->isShowing())
                continue;

            const auto r = getLocalArea (t.component, t.component->getLocalBounds());

            if (r.isEmpty())
                continue;

            bool mapped = false, armed = false;
            juce::String label;

            if (t.statusPrefix.isNotEmpty())
            {
                const int n = mapper.countWithPrefix (t.statusPrefix);
                mapped = n > 0;
                armed = mapper.isArmedWithPrefix (t.statusPrefix);
                label = n > 1 ? juce::String ("x") + juce::String (n) : juce::String();
            }
            else
            {
                const auto status = mapper.getStatus (t.id);
                mapped = status == MidiMapper::Status::mapped;
                armed = status == MidiMapper::Status::armed;
                label = mapper.getBindingText (t.id).upToFirstOccurrenceOf ("  (", false, false);
            }

            const auto fill = armed ? (blink ? juce::Colour (0xccff3b30) : juce::Colour (0x66ff3b30))
                            : mapped ? juce::Colour (0x992fbf5a)
                                     : juce::Colour (0x66e6c84a);

            g.setColour (fill);
            g.fillRect (r);
            g.setColour (armed ? juce::Colour (0xffff3b30) : mapped ? juce::Colour (0xff2fbf5a) : juce::Colour (0xffe6c84a));
            g.drawRect (r, 1);

            if (label.isNotEmpty())
            {
                g.setColour (juce::Colours::white);
                g.drawText (label, r, juce::Justification::centred, true);
            }
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        const auto p = e.getPosition();
        const Target* best = nullptr;
        int bestArea = std::numeric_limits<int>::max();
        const auto targets = getTargets();

        for (const auto& t : targets)
        {
            if (t.component == nullptr || ! t.component->isShowing())
                continue;

            const auto r = getLocalArea (t.component, t.component->getLocalBounds());

            if (r.contains (p) && r.getWidth() * r.getHeight() < bestArea)
            {
                best = &t;
                bestArea = r.getWidth() * r.getHeight();
            }
        }

        if (best == nullptr)
            return;

        const bool right = e.mods.isPopupMenu();
        const auto id = best->id;

        if (onClickTarget && onClickTarget (id, right))
            return;

        if (right)
            mapper.clearBinding (id);
        else
            mapper.arm (id);
    }

private:
    void timerCallback() override   { repaint(); }

    MidiMapper& mapper;
    TargetProvider getTargets;
    ClickHandler onClickTarget;
    juce::Component* excluded = nullptr;
    bool blink = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MidiLearnOverlay)
};
