// Mini simulateur de circuits - éditeur graphique (SFML 3)
#include <SFML/Graphics.hpp>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <optional>
#include <string>
#include <vector>
#include "Schema.hpp"

namespace {

constexpr float PAS = 20.f;           // taille d'un carreau
constexpr float LARGEUR = 1200.f;
constexpr float HAUTEUR = 800.f;
constexpr float HAUT_BARRE = 40.f;
constexpr float HAUT_SCOPE = 560.f;   // début de l'oscilloscope

enum class Outil { Selection, Fil, Resistance, Condensateur, Bobine, Tension, Courant, Masse, Sonde };

struct Bouton { Outil outil; const char* texte; sf::Keyboard::Key touche; };

const std::vector<Bouton> BOUTONS = {
    {Outil::Selection,    "Select (S)",  sf::Keyboard::Key::S},
    {Outil::Fil,          "Fil (F)",     sf::Keyboard::Key::F},
    {Outil::Resistance,   "Resist. (R)", sf::Keyboard::Key::R},
    {Outil::Condensateur, "Condo (C)",   sf::Keyboard::Key::C},
    {Outil::Bobine,       "Bobine (L)",  sf::Keyboard::Key::L},
    {Outil::Tension,      "V source (V)",sf::Keyboard::Key::V},
    {Outil::Courant,      "I source (I)",sf::Keyboard::Key::I},
    {Outil::Masse,        "Masse (G)",   sf::Keyboard::Key::G},
    {Outil::Sonde,        "Sonde (P)",   sf::Keyboard::Key::P},
};
constexpr float LARG_BOUTON = 120.f;

const sf::Color COULEURS_SONDES[] = {sf::Color::Yellow, sf::Color::Cyan, sf::Color::Magenta, sf::Color::Green};

sf::Vector2f ecran(const Point& p) { return {p.x * PAS, p.y * PAS}; }

void ligne(sf::RenderTarget& cible, sf::Vector2f a, sf::Vector2f b, sf::Color c) {
    sf::Vertex v[2] = {sf::Vertex{a, c}, sf::Vertex{b, c}};
    cible.draw(v, 2, sf::PrimitiveType::Lines);
}

void texte(sf::RenderTarget& cible, const sf::Font& police, const std::string& s,
           sf::Vector2f pos, sf::Color c = sf::Color::White, unsigned taille = 14) {
    sf::Text t(police, s, taille);
    t.setPosition(pos);
    t.setFillColor(c);
    cible.draw(t);
}

void disque(sf::RenderTarget& cible, sf::Vector2f pos, float r, sf::Color c) {
    sf::CircleShape s(r);
    s.setOrigin({r, r});
    s.setPosition(pos);
    s.setFillColor(c);
    cible.draw(s);
}

// 4700 -> "4.7k"
std::string format(double v) {
    if (std::fabs(v) < 1e-12) return "0";
    const char* prefixes[] = {"p", "n", "u", "m", "", "k", "M", "G"};
    int e = static_cast<int>(std::floor(std::log10(std::fabs(v)) / 3.0));
    e = std::clamp(e, -4, 3);
    char tampon[32];
    std::snprintf(tampon, sizeof tampon, "%.4g%s", v / std::pow(1000.0, e), prefixes[e + 4]);
    return tampon;
}

// "4.7k" -> 4700 (accepte la virgule ; m = milli, M = mega)
bool lireValeur(std::string s, double& v) {
    std::replace(s.begin(), s.end(), ',', '.');
    const char* debut = s.c_str();
    char* fin = nullptr;
    double x = std::strtod(debut, &fin);
    if (fin == debut) return false;
    switch (*fin) {
        case 'p': x *= 1e-12; break;
        case 'n': x *= 1e-9;  break;
        case 'u': x *= 1e-6;  break;
        case 'm': x *= 1e-3;  break;
        case 'k': x *= 1e3;   break;
        case 'M': x *= 1e6;   break;
        case '\0': break;
        default: return false;
    }
    if (*fin != '\0' && *(fin + 1) != '\0') return false;
    v = x;
    return true;
}

const char* unite(Type t) {
    switch (t) {
        case Type::Resistance:   return "Ohm";
        case Type::Condensateur: return "F";
        case Type::Bobine:       return "H";
        case Type::Tension:      return "V";
        case Type::Courant:      return "A";
        default:                 return "";
    }
}

Element nouvelElement(Outil o, Point p, int rotation) {
    switch (o) {
        case Outil::Resistance:   return {Type::Resistance, p, rotation, 1000.0};
        case Outil::Condensateur: return {Type::Condensateur, p, rotation, 1e-6};
        case Outil::Bobine:       return {Type::Bobine, p, rotation, 10e-3};
        case Outil::Tension:      return {Type::Tension, p, rotation, 5.0};
        case Outil::Courant:      return {Type::Courant, p, rotation, 1e-3};
        default:                  return {Type::Masse, p, 0, 0.0};
    }
}

void dessinerElement(sf::RenderTarget& cible, const sf::Font& police, const Element& e, sf::Color c) {
    sf::Vector2f a = ecran(e.pos);
    if (e.type == Type::Masse) {
        ligne(cible, a, a + sf::Vector2f(0, 10), c);
        for (int i = 0; i < 3; ++i) {
            float l = 12.f - 4.f * i, y = 10.f + 4.f * i;
            ligne(cible, a + sf::Vector2f(-l, y), a + sf::Vector2f(l, y), c);
        }
        disque(cible, a, 3.f, c);
        return;
    }
    sf::Vector2f b = ecran(e.borneB());
    sf::Vector2f u = (b - a) / (4.f * PAS);   // axe du composant
    sf::Vector2f n(-u.y, u.x);                // normale
    // (s le long de l'axe, d perpendiculaire)
    auto P = [&](float s, float d) { return a + u * s + n * d; };
    auto L = [&](float s1, float d1, float s2, float d2) { ligne(cible, P(s1, d1), P(s2, d2), c); };

    if (e.type == Type::Resistance) {
        L(0, 0, 20, 0); L(60, 0, 80, 0);
        L(20, -8, 60, -8); L(60, -8, 60, 8); L(60, 8, 20, 8); L(20, 8, 20, -8);
    } else if (e.type == Type::Condensateur) {
        L(0, 0, 35, 0); L(45, 0, 80, 0);
        L(35, -14, 35, 14); L(45, -14, 45, 14);
    } else if (e.type == Type::Bobine) {
        L(0, 0, 16, 0); L(64, 0, 80, 0);
        for (int boucle = 0; boucle < 4; ++boucle)
            for (int k = 0; k < 8; ++k) {
                float t1 = 3.14159f * k / 8.f, t2 = 3.14159f * (k + 1) / 8.f;
                float centre = 22.f + 12.f * boucle;
                L(centre - 6 * std::cos(t1), -9 * std::sin(t1), centre - 6 * std::cos(t2), -9 * std::sin(t2));
            }
    } else { // sources
        L(0, 0, 22, 0); L(58, 0, 80, 0);
        for (int k = 0; k < 32; ++k) {
            float t1 = 6.28318f * k / 32.f, t2 = 6.28318f * (k + 1) / 32.f;
            L(40 + 18 * std::cos(t1), 18 * std::sin(t1), 40 + 18 * std::cos(t2), 18 * std::sin(t2));
        }
        if (e.type == Type::Tension) {   // + côté première borne
            L(28, 0, 36, 0); L(32, -4, 32, 4);
            L(48, -4, 48, 4);
        } else {                         // flèche du courant
            L(28, 0, 52, 0); L(52, 0, 45, -6); L(52, 0, 45, 6);
        }
    }
    disque(cible, a, 3.f, c);
    disque(cible, b, 3.f, c);

    std::string label = format(e.valeur) + unite(e.type);
    if (e.freq > 0) label += " " + format(e.freq) + "Hz";
    sf::Vector2f milieu = (a + b) / 2.f;
    bool horizontal = e.rotation % 2 == 0;
    texte(cible, police, label,
          milieu + (horizontal ? sf::Vector2f(-20, -38) : sf::Vector2f(24, -8)), c);
}

float distanceSegment(sf::Vector2f p, sf::Vector2f a, sf::Vector2f b) {
    sf::Vector2f ab = b - a, ap = p - a;
    float l2 = ab.x * ab.x + ab.y * ab.y;
    float t = l2 > 0 ? std::clamp((ap.x * ab.x + ap.y * ab.y) / l2, 0.f, 1.f) : 0.f;
    sf::Vector2f d = ap - ab * t;
    return std::sqrt(d.x * d.x + d.y * d.y);
}

struct Application {
    std::vector<Element> elements;
    std::vector<Fil> fils;
    std::vector<Point> sondes;
    Resultat res;

    Outil outil = Outil::Selection;
    int rotation = 0;
    int selElement = -1, selFil = -1;
    std::optional<Point> debutFil;
    double duree = 10e-3;
    std::string saisie, message;
    bool enSaisie = false, saisieFreq = false;

    void invalider() { res = Resultat{}; }

    void choisir(Outil o) { outil = o; debutFil.reset(); selElement = selFil = -1; }

    void lancer() {
        res = simuler(elements, fils, duree);
        message = res.erreur.empty() ? "Simulation terminee" : res.erreur;
    }

    void clic(sf::Vector2f souris, Point p) {
        enSaisie = false;
        if (souris.y < HAUT_BARRE) {
            int i = static_cast<int>(souris.x / LARG_BOUTON);
            if (i >= 0 && i < static_cast<int>(BOUTONS.size())) choisir(BOUTONS[i].outil);
            return;
        }
        if (souris.y >= HAUT_SCOPE) return;

        if (outil == Outil::Selection) {
            selElement = selFil = -1;
            float meilleure = 15.f;
            for (int i = 0; i < static_cast<int>(elements.size()); ++i) {
                const Element& e = elements[i];
                sf::Vector2f a = ecran(e.pos);
                sf::Vector2f b = e.type == Type::Masse ? a + sf::Vector2f(0, 18) : ecran(e.borneB());
                float d = distanceSegment(souris, a, b);
                if (d < meilleure) { meilleure = d; selElement = i; selFil = -1; }
            }
            for (int i = 0; i < static_cast<int>(fils.size()); ++i) {
                float d = distanceSegment(souris, ecran(fils[i].a), ecran(fils[i].b));
                if (d < meilleure) { meilleure = d; selFil = i; selElement = -1; }
            }
        } else if (outil == Outil::Fil) {
            if (!debutFil) { debutFil = p; return; }
            if (p == *debutFil) { debutFil.reset(); return; }
            Point coude{p.x, debutFil->y};  // fil en L : horizontal puis vertical
            if (!(coude == *debutFil)) fils.push_back({*debutFil, coude});
            if (!(coude == p)) fils.push_back({coude, p});
            debutFil = p;                   // on peut enchaîner
            invalider();
        } else if (outil == Outil::Sonde) {
            auto it = std::find(sondes.begin(), sondes.end(), p);
            if (it != sondes.end()) { sondes.erase(it); return; }
            bool relie = false;
            for (const auto& e : elements)
                if (e.pos == p || (e.type != Type::Masse && e.borneB() == p)) relie = true;
            for (const auto& f : fils)
                if (surFil(p, f)) relie = true;
            if (!relie) message = "Place la sonde sur une borne ou un fil";
            else if (sondes.size() >= 4) message = "4 sondes maximum";
            else sondes.push_back(p);
        } else {
            elements.push_back(nouvelElement(outil, p, rotation));
            invalider();
        }
    }

    void supprimer() {
        if (selElement >= 0) elements.erase(elements.begin() + selElement);
        else if (selFil >= 0) fils.erase(fils.begin() + selFil);
        else return;
        selElement = selFil = -1;
        sondes.clear();
        invalider();
    }

    void ouvrirSaisie(bool frequence) {
        if (selElement < 0) { message = "Selectionne d'abord un composant (S puis clic)"; return; }
        Type t = elements[selElement].type;
        if (t == Type::Masse) return;
        if (frequence && t != Type::Tension && t != Type::Courant) return;
        enSaisie = true;
        saisieFreq = frequence;
        saisie.clear();
    }

    void caractere(char32_t c) {
        if (c == U'\b') { if (!saisie.empty()) saisie.pop_back(); }
        else if (c < 128 && (std::isdigit(static_cast<int>(c)) ||
                 std::string(".,-pnumkM").find(static_cast<char>(c)) != std::string::npos))
            saisie += static_cast<char>(c);
    }

    void validerSaisie() {
        enSaisie = false;
        double v = 0;
        if (selElement < 0 || !lireValeur(saisie, v)) { message = "Valeur invalide"; return; }
        Element& e = elements[selElement];
        bool passif = e.type == Type::Resistance || e.type == Type::Condensateur || e.type == Type::Bobine;
        if ((passif && v <= 0) || (saisieFreq && v < 0)) { message = "Valeur invalide"; return; }
        (saisieFreq ? e.freq : e.valeur) = v;
        invalider();
    }

    void touche(sf::Keyboard::Key k) {
        using K = sf::Keyboard::Key;
        if (enSaisie) {
            if (k == K::Enter) validerSaisie();
            else if (k == K::Escape) enSaisie = false;
            return;
        }
        for (const auto& b : BOUTONS)
            if (b.touche == k) { choisir(b.outil); return; }

        if (k == K::Escape) choisir(Outil::Selection);
        else if (k == K::Space) lancer();
        else if (k == K::Delete || k == K::Backspace) supprimer();
        else if (k == K::Enter) ouvrirSaisie(false);
        else if (k == K::H) ouvrirSaisie(true);
        else if (k == K::T) {
            if (selElement >= 0 && elements[selElement].type != Type::Masse) {
                // rotation autour du milieu
                Element& e = elements[selElement];
                Point b = e.borneB();
                Point m{(e.pos.x + b.x) / 2, (e.pos.y + b.y) / 2};
                e.rotation = (e.rotation + 1) % 4;
                Point nb = e.borneB();
                e.pos = {m.x - (nb.x - e.pos.x) / 2, m.y - (nb.y - e.pos.y) / 2};
                sondes.clear();
                invalider();
            } else {
                rotation = (rotation + 1) % 4;
            }
        }
        else if (k == K::Up)   { duree = std::min(duree * 10.0, 10.0); invalider(); }
        else if (k == K::Down) { duree = std::max(duree / 10.0, 1e-6); invalider(); }
        else if (k == K::N) {
            elements.clear(); fils.clear(); sondes.clear();
            selElement = selFil = -1; debutFil.reset(); invalider();
        }
    }

    void dessinerScope(sf::RenderTarget& cible, const sf::Font& police) const {
        sf::RectangleShape fond({LARGEUR, HAUTEUR - HAUT_SCOPE});
        fond.setPosition({0, HAUT_SCOPE});
        fond.setFillColor(sf::Color(8, 12, 10));
        cible.draw(fond);

        const float x0 = 90.f, x1 = LARGEUR - 20.f, y0 = HAUT_SCOPE + 15.f, y1 = HAUTEUR - 35.f;
        for (int i = 0; i <= 10; ++i) {
            float x = x0 + (x1 - x0) * i / 10.f;
            ligne(cible, {x, y0}, {x, y1}, sf::Color(45, 60, 50));
        }
        for (int i = 0; i <= 4; ++i) {
            float y = y0 + (y1 - y0) * i / 4.f;
            ligne(cible, {x0, y}, {x1, y}, sf::Color(45, 60, 50));
        }
        texte(cible, police, format(duree / 10.0) + "s/div  (fleches haut/bas)", {x0, y1 + 8});

        if (res.traces.empty() || sondes.empty()) {
            texte(cible, police, "Pose une sonde (P) puis lance la simulation (Espace)",
                  {x0 + 20, y0 + 20}, sf::Color(150, 150, 150));
            return;
        }
        double mini = 0, maxi = 0;
        for (const auto& s : sondes) {
            auto it = res.noeuds.find(s);
            int n = it != res.noeuds.end() ? it->second : noeudSurFil(s);
            if (n < 0) continue;
            for (double v : res.traces[n]) { mini = std::min(mini, v); maxi = std::max(maxi, v); }
        }
        if (maxi - mini < 1e-9) maxi = mini + 1.0;
        auto Y = [&](double v) { return y1 - static_cast<float>((v - mini) / (maxi - mini)) * (y1 - y0); };

        texte(cible, police, format(maxi) + "V", {8, y0 - 8});
        texte(cible, police, format(mini) + "V", {8, y1 - 8});

        for (std::size_t i = 0; i < sondes.size(); ++i) {
            auto it = res.noeuds.find(sondes[i]);
            int n = it != res.noeuds.end() ? it->second : noeudSurFil(sondes[i]);
            if (n < 0) continue;
            const auto& tr = res.traces[n];
            sf::VertexArray courbe(sf::PrimitiveType::LineStrip);
            for (std::size_t k = 0; k < tr.size(); ++k) {
                float x = x0 + (x1 - x0) * static_cast<float>(k + 1) / tr.size();
                courbe.append(sf::Vertex{{x, Y(tr[k])}, COULEURS_SONDES[i]});
            }
            cible.draw(courbe);
            texte(cible, police, "S" + std::to_string(i + 1) + " fin : " + format(tr.back()) + "V",
                  {x0 + 220.f + 170.f * i, y1 + 8}, COULEURS_SONDES[i]);
        }
    }

    // Sonde posée au milieu d'un fil : on prend le noeud de ce fil
    int noeudSurFil(const Point& p) const {
        for (const auto& f : fils)
            if (surFil(p, f)) {
                auto it = res.noeuds.find(f.a);
                if (it != res.noeuds.end()) return it->second;
            }
        return -1;
    }

    void dessiner(sf::RenderTarget& cible, const sf::Font& police, sf::Vector2f souris, Point p) const {
        sf::VertexArray grille(sf::PrimitiveType::Points);
        for (float x = 0; x < LARGEUR; x += PAS)
            for (float y = 3 * PAS; y < HAUT_SCOPE; y += PAS)
                grille.append(sf::Vertex{{x, y}, sf::Color(80, 80, 90)});
        cible.draw(grille);

        for (int i = 0; i < static_cast<int>(fils.size()); ++i) {
            sf::Color c = i == selFil ? sf::Color(255, 140, 0) : sf::Color(90, 200, 120);
            ligne(cible, ecran(fils[i].a), ecran(fils[i].b), c);
            disque(cible, ecran(fils[i].a), 2.5f, c);
            disque(cible, ecran(fils[i].b), 2.5f, c);
        }
        for (int i = 0; i < static_cast<int>(elements.size()); ++i)
            dessinerElement(cible, police, elements[i],
                            i == selElement ? sf::Color(255, 140, 0) : sf::Color(220, 220, 230));

        // Aperçu sous la souris
        if (souris.y > HAUT_BARRE && souris.y < HAUT_SCOPE) {
            const sf::Color apercu(120, 120, 200);
            if (outil == Outil::Fil && debutFil) {
                Point coude{p.x, debutFil->y};
                ligne(cible, ecran(*debutFil), ecran(coude), apercu);
                ligne(cible, ecran(coude), ecran(p), apercu);
            } else if (outil != Outil::Selection && outil != Outil::Fil && outil != Outil::Sonde) {
                dessinerElement(cible, police, nouvelElement(outil, p, rotation), apercu);
            } else if (outil != Outil::Selection) {
                disque(cible, ecran(p), 4.f, apercu);
            }
        }

        for (std::size_t i = 0; i < sondes.size(); ++i) {
            disque(cible, ecran(sondes[i]), 6.f, COULEURS_SONDES[i]);
            texte(cible, police, "S" + std::to_string(i + 1), ecran(sondes[i]) + sf::Vector2f(6, 4),
                  COULEURS_SONDES[i]);
        }

        // Barre d'outils
        for (std::size_t i = 0; i < BOUTONS.size(); ++i) {
            sf::RectangleShape r({LARG_BOUTON - 4, HAUT_BARRE - 8});
            r.setPosition({i * LARG_BOUTON + 2, 4});
            r.setFillColor(BOUTONS[i].outil == outil ? sf::Color(60, 100, 180) : sf::Color(50, 50, 60));
            cible.draw(r);
            texte(cible, police, BOUTONS[i].texte, {i * LARG_BOUTON + 10, 11});
        }

        dessinerScope(cible, police);

        texte(cible, police,
              "Espace: simuler | Entree: valeur | H: frequence source | T: tourner | Suppr: effacer | N: nouveau",
              {10, HAUT_SCOPE - 22}, sf::Color(160, 160, 170));
        std::string etat = message;
        if (enSaisie)
            etat = std::string(saisieFreq ? "Frequence (Hz, 0 = continu) : " : "Nouvelle valeur : ")
                   + saisie + "_";
        texte(cible, police, etat, {10, HAUT_BARRE + 4}, sf::Color(255, 210, 90), 16);
    }
};

} // namespace

int main() {
    sf::Font police;
    if (!police.openFromFile("C:/Windows/Fonts/arial.ttf") &&
        !police.openFromFile("/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf")) {
        std::cerr << "Police introuvable\n";
        return 1;
    }

    sf::RenderWindow fenetre(
        sf::VideoMode({static_cast<unsigned>(LARGEUR), static_cast<unsigned>(HAUTEUR)}),
        "Mini simulateur de circuits", sf::Style::Titlebar | sf::Style::Close);
    fenetre.setFramerateLimit(60);

    Application app;

    auto versGrille = [](sf::Vector2f s) {
        return Point{static_cast<int>(std::lround(s.x / PAS)), static_cast<int>(std::lround(s.y / PAS))};
    };

    while (fenetre.isOpen()) {
        while (const std::optional event = fenetre.pollEvent()) {
            if (event->is<sf::Event::Closed>()) {
                fenetre.close();
            } else if (const auto* m = event->getIf<sf::Event::MouseButtonPressed>()) {
                sf::Vector2f s = fenetre.mapPixelToCoords(m->position);
                if (m->button == sf::Mouse::Button::Left) app.clic(s, versGrille(s));
                else if (m->button == sf::Mouse::Button::Right) app.choisir(Outil::Selection);
            } else if (const auto* k = event->getIf<sf::Event::KeyPressed>()) {
                app.touche(k->code);
            } else if (const auto* t = event->getIf<sf::Event::TextEntered>()) {
                if (app.enSaisie) app.caractere(t->unicode);
            }
        }
        sf::Vector2f souris = fenetre.mapPixelToCoords(sf::Mouse::getPosition(fenetre));
        fenetre.clear(sf::Color(22, 22, 28));
        app.dessiner(fenetre, police, souris, versGrille(souris));
        fenetre.display();
    }
    return 0;
}