#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/MenuLayer.hpp>
#include <Geode/ui/OverlayManager.hpp>
#include <ctime>
#include <map>
#include <random>
#include <sstream>
#include <string>
#include <vector>

using namespace geode::prelude;

static std::mt19937& rng() {
    static std::mt19937 r{std::random_device{}()};
    return r;
}
static int azar(int n) {
    return std::uniform_int_distribution<int>(0, n - 1)(rng());
}
static bool opcion(char const* clave) {
    return Mod::get()->getSettingValue<bool>(clave);
}
static int numero(char const* clave) {
    return static_cast<int>(Mod::get()->getSettingValue<int64_t>(clave));
}

// ---------- Dialogos ----------

// Las fuentes de GD no dibujan tildes ni signos de apertura.
static std::string limpiar(std::string s) {
    static const std::pair<char const*, char const*> CAMBIOS[] = {
        {"á", "a"}, {"é", "e"}, {"í", "i"}, {"ó", "o"}, {"ú", "u"}, {"ü", "u"}, {"ñ", "n"},
        {"Á", "A"}, {"É", "E"}, {"Í", "I"}, {"Ó", "O"}, {"Ú", "U"}, {"Ñ", "N"},
        {"¡", ""}, {"¿", ""}, {"«", "\""}, {"»", "\""}
    };
    for (auto const& [de, a] : CAMBIOS) {
        std::string const viejo = de;
        for (size_t p = s.find(viejo); p != std::string::npos; p = s.find(viejo, p)) {
            s.replace(p, viejo.size(), a);
        }
    }
    return s;
}

struct Seccion {
    std::vector<std::string> frases;
    std::vector<int> bolsa; // para no repetir hasta usar todas
    int ultima = -1;
};

static std::map<std::string, Seccion> s_dialogos;

static void leerDialogos(asp::fs::Path const& ruta) {
    auto texto = utils::file::readString(ruta);
    if (!texto) return;
    std::istringstream entrada(texto.unwrap());
    std::string linea, seccion;
    while (std::getline(entrada, linea)) {
        if (!linea.empty() && linea.back() == '\r') linea.pop_back();
        if (linea.empty() || linea[0] == '#') continue;
        if (linea.size() > 2 && linea.front() == '[' && linea.back() == ']') {
            seccion = linea.substr(1, linea.size() - 2);
        } else if (!seccion.empty()) {
            s_dialogos[seccion].frases.push_back(limpiar(linea));
        }
    }
}

static std::string frase(std::string const& clave) {
    auto it = s_dialogos.find(clave);
    if (it == s_dialogos.end() || it->second.frases.empty()) return "...";
    auto& s = it->second;
    if (s.bolsa.empty()) {
        for (int i = 0; i < static_cast<int>(s.frases.size()); i++) s.bolsa.push_back(i);
    }
    int k = azar(static_cast<int>(s.bolsa.size()));
    if (s.bolsa[k] == s.ultima && s.bolsa.size() > 1) k = (k + 1) % static_cast<int>(s.bolsa.size());
    s.ultima = s.bolsa[k];
    s.bolsa.erase(s.bolsa.begin() + k);
    return s.frases[s.ultima];
}

// ---------- Confianza ----------

static const char* NOMBRES_NIVEL[] = {"Desconocidos", "Companeros", "Amigos", "Grandes amigos", "Mejores companeros"};

static int nivelDe(int64_t puntos) {
    if (puntos >= 600) return 5;
    if (puntos >= 250) return 4;
    if (puntos >= 100) return 3;
    if (puntos >= 30) return 2;
    return 1;
}
static int64_t confianza() {
    return Mod::get()->getSavedValue<int64_t>("confianza", 0);
}

// ---------- Ralsei ----------

enum class Gesto { Salto, Saludo, Inclinar, Reir, Reverencia, Temblor };

static CCDrawNode* corazon(float r) {
    auto d = CCDrawNode::create();
    ccColor4F const rojo{1.f, 0.15f, 0.3f, 1.f};
    d->drawDot({-r * 0.8f, 0.f}, r, rojo);
    d->drawDot({r * 0.8f, 0.f}, r, rojo);
    CCPoint punta[3] = {{-r * 1.7f, -r * 0.3f}, {r * 1.7f, -r * 0.3f}, {0.f, -r * 2.2f}};
    d->drawPolygon(punta, 3, rojo, 0.f, rojo);
    return d;
}

class Ralsei : public CCNode, public CCTouchDelegate {
    CCNode* m_cuerpo = nullptr;   // gestos (saltar, inclinarse...)
    CCNode* m_respira = nullptr;  // respiracion
    CCSprite* m_imagen = nullptr;
    CCSprite* m_aura = nullptr;
    CCDrawNode* m_alma = nullptr;
    CCNode* m_globo = nullptr;
    extension::CCScale9Sprite* m_fondo = nullptr;
    CCLabelBMFont* m_texto = nullptr;
    std::string m_cara = "feliz";
    float m_reloj = 0.f;      // ultima frase automatica
    float m_quieto = 0.f;     // sin tocar la pantalla
    float m_minuto = 0.f;
    float m_gesto = 8.f;      // proximo gesto en silencio
    float m_presionado = -1.f;
    int m_intentos = 0;
    int m_seguidos = 0;       // toques seguidos
    float m_sinToque = 99.f;  // segundos desde el ultimo toque
    int m_muertesSeguidas = 0;
    int m_ultimoPct = -100;
    bool m_enPausa = false;
    bool m_ocupado = false;   // muerto o completado
    bool m_huevo = false;     // mensaje secreto en pantalla
    bool m_huevoHecho = false;
    bool m_fuera = false;     // se fue de paseo
    int m_pctPrevio = -1;
    float m_salidaEn = -1.f;  // segundos para irse (-1: no se va)
    float m_vuelveEn = 0.f;
    int m_vuelvePct = 92;
    float m_desvio = 0.f;     // 0 en pantalla, 1 fuera
    float m_irseEn = -1.f;    // despidiendose antes de irse enojado
    bool m_porToque = false;  // se fue porque lo tocaron mucho

    static std::string ruta(std::string const& nombre) {
        return (Mod::get()->getResourcesDir() / (nombre + ".png")).string();
    }
    static bool permitida(std::string const& cara) {
        return Mod::get()->getSettingValue<bool>("exp-" + cara);
    }

    bool cargar(std::string const& archivo) {
        auto tex = CCTextureCache::sharedTextureCache()->addImage(ruta(archivo).c_str(), false);
        if (!tex) return false;
        tex->setAliasTexParameters(); // pixel art nitido
        auto tam = tex->getContentSize();
        m_imagen->setTexture(tex);
        m_imagen->setTextureRect({0.f, 0.f, tam.width, tam.height});
        m_imagen->setScale(static_cast<float>(numero("alto")) / tam.height);
        return true;
    }

    void colocar() {
        auto pos = Mod::get()->getSettingValue<std::string>("posicion");
        bool derecha = pos.find("derecha") != std::string::npos;
        bool arriba = pos.find("arriba") != std::string::npos;
        auto pantalla = CCDirector::get()->getWinSize();
        float alto = static_cast<float>(numero("alto"));
        float medio = alto / 2.f;
        float fuera = m_desvio * (alto + 40.f) * (derecha ? 1.f : -1.f);
        this->setPosition({(derecha ? pantalla.width - medio - 6.f : medio + 6.f) + fuera,
                           arriba ? pantalla.height - alto - 14.f : 10.f});
        m_globo->setPosition({(derecha ? -1.f : 1.f) * (medio + 90.f), alto * 0.6f});
        m_alma->setPosition({(derecha ? -1.f : 1.f) * (medio + 2.f), 12.f});
    }

    void poner(std::string cara) {
        if (!permitida(cara)) cara = "feliz";
        bool cambia = cara != m_cara;
        m_cara = cara;
        this->cargar(m_cara);
        if (cambia && opcion("animaciones")) {
            // transicion suave entre expresiones
            m_imagen->stopActionByTag(2);
            m_imagen->setOpacity(90);
            auto fundido = CCFadeTo::create(0.2f, this->opacidad());
            fundido->setTag(2);
            m_imagen->runAction(fundido);
        } else {
            m_imagen->setOpacity(this->opacidad());
        }
    }

    GLubyte opacidad() {
        return PlayLayer::get() && !m_enPausa ? static_cast<GLubyte>(numero("opacidad") * 255 / 100) : 255;
    }

    void gesto(Gesto g) {
        if (!opcion("animaciones")) return;
        m_cuerpo->stopAllActions();
        m_cuerpo->setPosition({0.f, 0.f});
        m_cuerpo->setRotation(0.f);
        m_cuerpo->setScale(1.f);
        CCAction* a = nullptr;
        switch (g) {
            case Gesto::Salto:
                a = CCSequence::create(
                    CCEaseSineOut::create(CCMoveTo::create(0.14f, {0.f, 16.f})),
                    CCEaseBounceOut::create(CCMoveTo::create(0.36f, {0.f, 0.f})), nullptr);
                break;
            case Gesto::Saludo:
                a = CCSequence::create(
                    CCRotateTo::create(0.14f, 10.f), CCRotateTo::create(0.14f, -10.f),
                    CCRotateTo::create(0.14f, 10.f), CCRotateTo::create(0.14f, -10.f),
                    CCRotateTo::create(0.14f, 0.f), nullptr);
                break;
            case Gesto::Inclinar:
                a = CCSequence::create(
                    CCEaseSineInOut::create(CCRotateTo::create(0.4f, azar(2) ? 9.f : -9.f)),
                    CCDelayTime::create(0.7f),
                    CCEaseSineInOut::create(CCRotateTo::create(0.4f, 0.f)), nullptr);
                break;
            case Gesto::Reir:
                a = CCRepeat::create(CCSequence::create(
                    CCMoveTo::create(0.07f, {0.f, 4.f}), CCMoveTo::create(0.07f, {0.f, 0.f}), nullptr), 4);
                break;
            case Gesto::Reverencia:
                a = CCSequence::create(
                    CCScaleTo::create(0.25f, 1.05f, 0.75f), CCDelayTime::create(0.35f),
                    CCScaleTo::create(0.25f, 1.f, 1.f), nullptr);
                break;
            case Gesto::Temblor:
                a = CCSequence::create(CCRepeat::create(CCSequence::create(
                    CCMoveTo::create(0.04f, {3.f, 0.f}), CCMoveTo::create(0.04f, {-3.f, 0.f}), nullptr), 5),
                    CCMoveTo::create(0.04f, {0.f, 0.f}), nullptr);
                break;
        }
        m_cuerpo->runAction(a);
    }

    void mover(float dt) {
        float meta = m_fuera ? 1.f : 0.f;
        if (m_desvio == meta) return;
        float paso = opcion("animaciones") ? dt * 2.f : 1.f;
        m_desvio = m_fuera ? std::min(meta, m_desvio + paso) : std::max(meta, m_desvio - paso);
        this->colocar();
    }

    static float tiempoFuera() {
        int a = numero("fuera-min"), b = numero("fuera-max");
        if (a > b) std::swap(a, b);
        return static_cast<float>(a + azar(b - a + 1));
    }

    void irse() {
        m_fuera = true;
        m_irseEn = -1.f;
        m_salidaEn = -1.f;
        m_vuelveEn = tiempoFuera();
        m_vuelvePct = 90 + azar(6); // siempre vuelve antes del 90-95%
        this->stopAllActions();
        m_globo->setVisible(false);
    }

    void programarPaseo() {
        m_fuera = false;
        m_irseEn = -1.f;
        m_porToque = false;
        m_salidaEn = -1.f;
        if (opcion("paseos") && azar(100) < numero("paseos-prob")) {
            m_salidaEn = 2.f + azar(12);
        }
    }

    void volver(std::string const& clave) {
        if (m_irseEn > 0.f) { // despedida cancelada: quitar el globo
            m_globo->setVisible(false);
            m_porToque = false;
        }
        m_irseEn = -1.f;
        if (!m_fuera) return;
        m_fuera = false;
        m_porToque = false;
        m_salidaEn = -1.f; // una salida por intento
        if (!clave.empty()) this->decir("feliz", frase(clave), Gesto::Saludo);
    }

    void quitarHuevo() {
        if (!m_huevo) return;
        m_huevo = false;
        this->stopAllActions();
        m_globo->setVisible(false);
    }

    // mensaje secreto y paseos, solo mientras el intento corre
    void intento(PlayLayer* nivel, float dt) {
        bool plataforma = nivel->m_level->isPlatformer();
        int pct = plataforma ? 0 : nivel->getCurrentPercentInt();

        if (!plataforma && opcion("huevo") && !m_huevoHecho) {
            int meta = numero("huevo-pct");
            if (m_pctPrevio >= 0 && m_pctPrevio < meta && pct >= meta) {
                m_huevoHecho = true;
                auto texto = limpiar(Mod::get()->getSettingValue<std::string>("huevo-texto"));
                if (!texto.empty()) {
                    this->volver("");
                    this->decir("especial", texto, Gesto::Salto);
                    m_huevo = true;
                    this->stopAllActions(); // no se borra hasta que acabe el intento
                }
            }
        }
        m_pctPrevio = pct;

        if (m_fuera) {
            // el tiempo se cuenta en tic(); aqui solo la regla del 90%
            if (!plataforma && pct >= m_vuelvePct) this->volver("regreso_final");
            else if (!m_porToque) {
                m_vuelveEn -= dt;
                if (m_vuelveEn <= 0.f) this->volver("regreso_viaje");
            }
        } else if (m_salidaEn > 0.f && !m_huevo) {
            m_salidaEn -= dt;
            if (m_salidaEn <= 0.f && pct < 80) this->irse();
        }
    }

    void callar() {
        m_globo->setVisible(false);
        if (!m_ocupado) this->poner(this->caraDeReposo());
    }

    std::string caraDeReposo() {
        if (opcion("weird-route") && azar(12) == 0) return "especial";
        return "feliz";
    }

    // gestos aunque no hable: mirar, cerrar los ojos, moverse, saludar
    void gestoEnSilencio() {
        if (!opcion("animaciones") || m_globo->isVisible() || m_ocupado) return;
        switch (azar(5)) {
            case 0: m_imagen->setFlipX(!m_imagen->isFlipX()); break;
            case 1: this->gesto(Gesto::Inclinar); break;
            case 2: this->gesto(Gesto::Saludo); break;
            case 3:
                this->poner("confiado");
                this->scheduleOnce(schedule_selector(Ralsei::abrirOjos), 0.7f);
                break;
            default: this->gesto(Gesto::Reverencia); break;
        }
    }

    void abrirOjos(float) {
        if (!m_globo->isVisible() && !m_ocupado) this->poner("feliz");
    }

    // Parpadeo real si existe <expresion>-parpadeo.png
    void parpadear(float) {
        if (!this->isVisible() || !opcion("animaciones")) return;
        if ((Mod::get()->getResourcesDir() / (m_cara + "-parpadeo.png")).exists()
            && this->cargar(m_cara + "-parpadeo")) {
            this->scheduleOnce(schedule_selector(Ralsei::finParpadeo), 0.12f);
        }
    }
    void finParpadeo(float) {
        this->cargar(m_cara);
    }

    void lluviaDeCorazones() {
        float alto = static_cast<float>(numero("alto"));
        for (int i = 0; i < 12; i++) {
            auto c = corazon(3.f);
            c->setPosition({static_cast<float>(azar(80) - 40), alto * 0.5f});
            c->runAction(CCSequence::create(
                CCDelayTime::create(i * 0.12f),
                CCMoveBy::create(1.1f, {static_cast<float>(azar(50) - 25), 50.f + azar(40)}),
                CCCallFunc::create(c, callfunc_selector(CCNode::removeFromParent)), nullptr));
            this->addChild(c, 3);
        }
    }

    void menuDeltarune() {
        createQuickPopup("Ralsei", "Que quieres hacer?", "MERCY", "ACT",
            [](FLAlertLayer*, bool act) {
                auto r = Ralsei::s_yo;
                if (!r) return;
                r->sumar(2);
                if (act) r->decir("avergonzado", frase("act"), Gesto::Reverencia);
                else r->decir("conmovido", frase("mercy"), Gesto::Inclinar);
            });
    }

    void tocar() {
        auto total = Mod::get()->getSavedValue<int64_t>("toques", 0) + 1;
        Mod::get()->setSavedValue<int64_t>("toques", total);
        // muchos toques seguidos lo molestan
        m_seguidos = m_sinToque < 3.f ? m_seguidos + 1 : 1;
        m_sinToque = 0.f;
        bool molesto = m_seguidos >= 5;
        auto juego = PlayLayer::get();
        bool tarde = juego && !juego->m_level->isPlatformer() && juego->getCurrentPercentInt() >= 80;
        if (opcion("irse-toques") && m_seguidos >= numero("irse-toques-num") && !tarde && !m_huevo) {
            m_seguidos = 0;
            m_reloj = 0.f;
            this->decir("furioso", frase("adios_enfado"), Gesto::Temblor);
            m_porToque = true;
            m_irseEn = 1.8f;
            this->stopAllActions(); // la despedida se ve hasta que sale
            return;
        }
        if (!molesto && m_reloj > 2.f) this->sumar(1);
        m_reloj = 0.f;
        if (molesto) {
            char const* cara = m_seguidos >= 12 ? "furioso" : m_seguidos >= 8 ? "enojado" : "enfadado";
            this->decir(cara, frase(std::string("molesto_") + cara), Gesto::Temblor);
            return;
        }
        if (total % 25 == 0) {
            this->decir("conmovido", frase("muchos_toques"), Gesto::Salto);
            return;
        }
        int nivel = nivelDe(confianza());
        std::vector<std::string> caras = {"feliz", "timido", "sorprendido", "avergonzado"};
        if (nivel >= 2) caras.push_back("confiado");
        if (nivel >= 3) caras.push_back("conmovido");
        if (nivel >= 4) caras.push_back("alegre");
        if (nivel >= 5 || opcion("weird-route")) caras.push_back("especial");
        auto cara = caras[azar(static_cast<int>(caras.size()))];
        std::string texto;
        if (opcion("weird-route") && azar(4) == 0) { cara = "especial"; texto = frase("secreto"); }
        else if (nivel >= 2 && azar(5) == 0) texto = frase("nivel" + std::to_string(2 + azar(nivel - 1)));
        else if (azar(3) == 0) texto = frase(cara);
        else texto = frase("toque");
        this->decir(cara, texto, static_cast<Gesto>(azar(5)));
    }

    bool iniciar() {
        if (!CCNode::init()) return false;
        if (s_dialogos.empty()) {
            leerDialogos(Mod::get()->getResourcesDir() / "dialogos.txt");
            leerDialogos(Mod::get()->getConfigDir() / "dialogos.txt");
        }

        m_cuerpo = CCNode::create();
        m_respira = CCNode::create();
        m_cuerpo->addChild(m_respira);
        this->addChild(m_cuerpo);

        m_imagen = CCSprite::create(ruta("feliz").c_str());
        m_aura = CCSprite::create(ruta("feliz").c_str());
        if (!m_imagen || !m_aura) return false;
        m_aura->setAnchorPoint({0.5f, 0.f});
        m_aura->setColor({150, 60, 255});
        m_aura->setOpacity(90);
        m_respira->addChild(m_aura);
        m_imagen->setAnchorPoint({0.5f, 0.f});
        m_respira->addChild(m_imagen, 1);

        m_alma = corazon(4.f);
        this->addChild(m_alma, 2);

        m_globo = CCNode::create();
        m_fondo = extension::CCScale9Sprite::create("square02_001.png");
        m_fondo->setContentSize({170.f, 56.f});
        m_fondo->setOpacity(190);
        m_globo->addChild(m_fondo);
        m_texto = CCLabelBMFont::create("", "chatFont.fnt", 160.f / 0.65f, kCCTextAlignmentCenter);
        m_texto->setScale(0.65f);
        m_globo->addChild(m_texto, 1);
        m_globo->setVisible(false);
        this->addChild(m_globo, 4);

        this->poner("feliz");
        this->colocar();
        this->setVisible(false);
        m_respira->runAction(CCRepeatForever::create(CCSequence::create(
            CCEaseSineInOut::create(CCScaleTo::create(1.3f, 1.f, 1.035f)),
            CCEaseSineInOut::create(CCScaleTo::create(1.3f, 1.f, 1.f)), nullptr)));
        // solo escucha: no bloquea el salto ni los botones
        CCDirector::get()->getTouchDispatcher()->addTargetedDelegate(this, -5000, false);
        this->schedule(schedule_selector(Ralsei::tic), 0.1f);
        this->schedule(schedule_selector(Ralsei::mover));
        this->schedule(schedule_selector(Ralsei::parpadear), 3.7f);
        return true;
    }

    void tic(float dt) {
        auto nivel = PlayLayer::get();
        bool mostrar = opcion("activado") && (nivel || opcion("en-menus"));
        this->setVisible(mostrar);
        if (!mostrar) {
            m_presionado = -1.f;
            m_globo->setVisible(false);
            return;
        }
        this->colocar();
        m_imagen->setScale(static_cast<float>(numero("alto")) / m_imagen->getContentSize().height);
        bool oscuro = opcion("dark-world");
        m_aura->setVisible(oscuro);
        if (oscuro) {
            auto tex = m_imagen->getTexture();
            m_aura->setTexture(tex);
            m_aura->setTextureRect(m_imagen->getTextureRect());
            m_aura->setScale(m_imagen->getScale() * 1.12f);
            m_aura->setFlipX(m_imagen->isFlipX());
        }
        m_imagen->setColor(oscuro ? ccColor3B{200, 185, 255} : ccColor3B{255, 255, 255});
        m_alma->setVisible(opcion("soul-mode") && nivel);
        if (!m_imagen->getActionByTag(2)) m_imagen->setOpacity(this->opacidad());

        if (m_presionado >= 0.f) {
            m_presionado += dt;
            if (m_presionado >= 0.6f && (!nivel || nivel->m_isPaused)) {
                m_presionado = -1.f;
                this->menuDeltarune();
            }
        }

        bool pausa = nivel && nivel->m_isPaused;
        if (pausa != m_enPausa) {
            m_enPausa = pausa;
            m_reloj = 0.f;
            if (nivel && !nivel->m_hasCompletedLevel) {
                if (pausa) this->decir("confiado", frase("pausa"), Gesto::Inclinar);
                else if (opcion("en-intentos")) this->decir("feliz", frase("reanudar"), Gesto::Saludo);
            }
        }

        if (nivel && !pausa) {
            m_minuto += dt;
            if (m_minuto >= 60.f) { m_minuto = 0.f; this->sumar(1); }
        }

        if ((m_gesto -= dt) <= 0.f) {
            m_gesto = 4.f + azar(7);
            this->gestoEnSilencio();
        }

        if (nivel && !pausa && !m_ocupado && !nivel->m_hasCompletedLevel) this->intento(nivel, dt);

        // se fue enojado: primero se despide, y vuelve aunque sea en menus o pausa
        if (m_irseEn > 0.f && (m_irseEn -= dt) <= 0.f) this->irse();
        if (m_fuera && m_porToque && (m_vuelveEn -= dt) <= 0.f) this->volver("regreso_enfado");

        m_quieto += dt;
        m_sinToque += dt;
        if (!nivel && m_quieto > 90.f) {
            m_quieto = 0.f;
            m_reloj = 0.f;
            if (azar(2)) this->decir("preocupado", frase("esperando"), Gesto::Inclinar);
            else this->decir("dormilon", frase("dormilon"), Gesto::Reverencia);
            return;
        }

        if (m_ocupado || (nivel && !pausa && !opcion("en-intentos"))) return;
        m_reloj += dt;
        if (m_reloj < numero("intervalo")) return;
        m_reloj = 0.f;
        static std::vector<std::string> const JUGANDO = {"feliz", "decidido", "confiado"};
        static std::vector<std::string> const FUERA = {"feliz", "timido", "confiado", "dormilon", "avergonzado"};
        auto const& lista = nivel ? JUGANDO : FUERA;
        auto cara = lista[azar(static_cast<int>(lista.size()))];
        if (opcion("soul-mode") && nivel && azar(6) == 0) this->decir("conmovido", frase("soul"), Gesto::Salto);
        else if (opcion("weird-route") && azar(5) == 0) this->decir("especial", frase("secreto"), Gesto::Inclinar);
        else this->decir(cara, frase(cara), Gesto::Salto);
    }

    bool ccTouchBegan(CCTouch* toque, CCEvent*) override {
        m_quieto = 0.f;
        if (!this->isVisible() || m_fuera || m_irseEn > 0.f || !opcion("interacciones")) return false;
        auto p = m_imagen->convertToNodeSpace(toque->getLocation());
        auto tam = m_imagen->getContentSize();
        if (!CCRect(0.f, 0.f, tam.width, tam.height).containsPoint(p)) return false;
        m_presionado = 0.f;
        return true; // swallow=false: el juego recibe el toque igual
    }
    void ccTouchEnded(CCTouch*, CCEvent*) override {
        if (m_presionado >= 0.f) this->tocar();
        m_presionado = -1.f;
    }
    void ccTouchCancelled(CCTouch*, CCEvent*) override {
        m_presionado = -1.f;
    }

public:
    static inline Ralsei* s_yo = nullptr;

    static Ralsei* create() {
        auto r = new Ralsei();
        if (r->iniciar()) {
            r->autorelease();
            return r;
        }
        delete r;
        return nullptr;
    }

    void decir(std::string const& cara, std::string const& texto, Gesto g) {
        if (m_fuera || m_huevo || m_irseEn > 0.f) return;
        this->poner(cara);
        if (!opcion("activado")) return;
        m_texto->setString(texto.c_str(), true);
        float alto = m_texto->getContentSize().height * m_texto->getScale();
        m_fondo->setContentSize({170.f, std::max(44.f, alto + 16.f)});
        m_globo->setVisible(true);
        this->gesto(g);
        if (opcion("sonidos")) {
            auto voz = (Mod::get()->getResourcesDir() / "voz.wav").string();
            FMODAudioEngine::sharedEngine()->playEffect(voz.c_str());
        }
        this->stopAllActions();
        this->runAction(CCSequence::create(
            CCDelayTime::create(static_cast<float>(numero("duracion"))),
            CCCallFunc::create(this, callfunc_selector(Ralsei::callar)), nullptr));
    }

    void sumar(int puntos) {
        auto antes = confianza();
        Mod::get()->setSavedValue<int64_t>("confianza", antes + puntos);
        int nivel = nivelDe(antes + puntos);
        if (nivel > nivelDe(antes)) {
            Notification::create(fmt::format("Confianza nivel {}: {}", nivel, NOMBRES_NIVEL[nivel - 1]),
                NotificationIcon::Success)->show();
        }
    }

    void nuevoNivel() {
        m_ocupado = false;
        m_muertesSeguidas = 0;
        m_ultimoPct = -100;
        m_reloj = 0.f;
        m_enPausa = false;
    }

    void reiniciar() {
        m_ocupado = false;
        this->quitarHuevo();
        m_huevoHecho = false;
        m_pctPrevio = -1;
        this->programarPaseo();
        if (!m_globo->isVisible()) this->poner("feliz");
    }

    void morir(int pct, bool plataforma) {
        if (m_ocupado) return;
        m_ocupado = true;
        m_reloj = 0.f;
        m_intentos++;
        m_muertesSeguidas = std::abs(pct - m_ultimoPct) <= 2 ? m_muertesSeguidas + 1 : 0;
        m_ultimoPct = pct;
        this->quitarHuevo();
        bool deViaje = m_fuera;
        this->volver(""); // el intento acabo
        if (!opcion("activado")) return;

        std::string cara, clave;
        Gesto g = Gesto::Inclinar;
        if (plataforma) { cara = azar(2) ? "triste" : "decidido"; }
        else if (pct >= 99) { cara = "sorprendido"; clave = "muerte_99"; g = Gesto::Temblor; }
        else if (pct >= 90) { cara = azar(2) ? "sorprendido" : "triste"; if (azar(2)) clave = "muerte_90"; g = Gesto::Temblor; }
        else if (pct >= 80) { cara = "sorprendido"; g = Gesto::Temblor; }
        else if (pct >= 60) { cara = azar(2) ? "alegre" : "conmovido"; g = Gesto::Salto; }
        else if (pct >= 40) { cara = "preocupado"; if (pct >= 49 && pct <= 51) clave = "muerte_50"; }
        else if (pct >= 10) { cara = azar(2) ? "feliz" : "decidido"; g = Gesto::Salto; }
        else { cara = azar(2) ? "sorprendido" : "decepcionado"; if (pct <= 1) clave = "muerte_1"; }

        // morir muchas veces en el mismo sitio lo desespera
        if (pct < 90 && m_muertesSeguidas >= 6) { cara = "furioso"; clave.clear(); g = Gesto::Temblor; }
        else if (pct < 90 && m_muertesSeguidas >= 3) { cara = azar(2) ? "enojado" : "enfadado"; clave.clear(); g = Gesto::Temblor; }

        bool especial = pct >= 90 || m_intentos % 50 == 0;
        if (m_intentos % 50 == 0) { cara = "dormilon"; clave = "muchos_intentos"; }

        // murio mientras Ralsei estaba de paseo: siempre lo comenta
        if (deViaje) { cara = "preocupado"; clave = "muerte_paseo"; g = Gesto::Saludo; especial = true; }

        this->poner(cara);
        this->gesto(g);
        // no habla en cada muerte para no cansar
        if (!opcion("en-intentos") || (!especial && azar(3) == 0)) return;
        std::string texto = frase(clave.empty() ? cara : clave);
        if (pct >= 99 && !plataforma && !deViaje) texto = "................\n" + texto;
        this->decir(cara, texto, g);
    }

    void completar(bool dificil) {
        m_ocupado = true;
        m_reloj = 0.f;
        this->sumar(dificil ? 15 : 5);
        this->quitarHuevo();
        this->volver("");
        if (!opcion("activado")) return;
        this->decir("alegre", frase(dificil ? "completar_dificil" : azar(2) ? "completar" : "alegre"), Gesto::Salto);
        if (opcion("animaciones")) {
            this->lluviaDeCorazones();
            m_cuerpo->stopAllActions();
            m_cuerpo->runAction(CCJumpTo::create(1.6f, {0.f, 0.f}, 24.f, 4));
        }
    }

    void abandonar() {
        m_ocupado = false;
        this->quitarHuevo();
        this->volver("");
        m_salidaEn = -1.f;
        m_enPausa = false;
        this->decir("confiado", frase("abandonar"), Gesto::Saludo);
    }
};

class $modify(MenuLayer) {
    bool init() {
        if (!MenuLayer::init()) return false;
        if (Ralsei::s_yo) return true;

        Ralsei::s_yo = Ralsei::create();
        if (!Ralsei::s_yo) return true;
        OverlayManager::get()->addChild(Ralsei::s_yo, 100);

        auto ahora = static_cast<int64_t>(std::time(nullptr));
        auto antes = Mod::get()->getSavedValue<int64_t>("ultima-vez", 0);
        Mod::get()->setSavedValue<int64_t>("ultima-vez", ahora);
        if (antes == 0) Ralsei::s_yo->decir("timido", frase("lema"), Gesto::Saludo);
        else if (ahora - antes > 3 * 24 * 3600) Ralsei::s_yo->decir("conmovido", frase("regreso"), Gesto::Salto);
        else Ralsei::s_yo->decir("feliz", frase("toque"), Gesto::Saludo);
        return true;
    }
};

class $modify(PlayLayer) {
    bool init(GJGameLevel* level, bool dontCreateObjects) {
        if (Ralsei::s_yo) Ralsei::s_yo->nuevoNivel();
        return PlayLayer::init(level, dontCreateObjects);
    }

    void destroyPlayer(PlayerObject* player, GameObject* object) {
        PlayLayer::destroyPlayer(player, object);
        if (object == m_anticheatSpike || !player || !player->m_isDead) return;
        if (Ralsei::s_yo) Ralsei::s_yo->morir(this->getCurrentPercentInt(), m_level->isPlatformer());
    }

    void resetLevel() {
        PlayLayer::resetLevel();
        if (Ralsei::s_yo) Ralsei::s_yo->reiniciar();
    }

    void levelComplete() {
        PlayLayer::levelComplete();
        if (Ralsei::s_yo) Ralsei::s_yo->completar(m_level->m_demon.value() > 0);
    }

    void onQuit() {
        PlayLayer::onQuit();
        if (Ralsei::s_yo) Ralsei::s_yo->abandonar();
    }
};
