#pragma once
// Schéma dessiné sur une grille -> netlist -> simulation (sans SFML)
#include <map>
#include <numeric>
#include <string>
#include <utility>
#include <vector>
#include "Circuit.hpp"

struct Point {
    int x = 0, y = 0;
    bool operator<(const Point& o) const { return x != o.x ? x < o.x : y < o.y; }
    bool operator==(const Point& o) const { return x == o.x && y == o.y; }
};

enum class Type { Resistance, Condensateur, Bobine, Tension, Courant, Masse };

struct Element {
    Type type;
    Point pos;          // première borne (a)
    int rotation = 0;   // 0 droite, 1 bas, 2 gauche, 3 haut
    double valeur = 0;
    double freq = 0;    // sources : 0 = continu

    Point borneB() const {
        const int dx[] = {4, 0, -4, 0}, dy[] = {0, 4, 0, -4};
        return {pos.x + dx[rotation], pos.y + dy[rotation]};
    }
};

struct Fil { Point a, b; }; // segment horizontal ou vertical

inline bool surFil(const Point& p, const Fil& f) {
    if (f.a.x == f.b.x)
        return p.x == f.a.x && p.y >= std::min(f.a.y, f.b.y) && p.y <= std::max(f.a.y, f.b.y);
    return p.y == f.a.y && p.x >= std::min(f.a.x, f.b.x) && p.x <= std::max(f.a.x, f.b.x);
}

struct UnionFind {
    std::vector<int> parent;
    explicit UnionFind(int n) : parent(n) { std::iota(parent.begin(), parent.end(), 0); }
    int trouver(int i) {
        while (parent[i] != i) i = parent[i] = parent[parent[i]];
        return i;
    }
    void unir(int a, int b) { parent[trouver(a)] = trouver(b); }
};

struct Resultat {
    std::string erreur;                       // vide si tout va bien
    std::map<Point, int> noeuds;              // borne ou extrémité de fil -> noeud
    std::vector<std::vector<double>> traces;  // traces[noeud][echantillon]
    double duree = 0;
};

inline Resultat simuler(const std::vector<Element>& elements, const std::vector<Fil>& fils,
                        double duree, int nbPas = 10000) {
    Resultat res;
    res.duree = duree;

    // 1. Points électriques
    std::map<Point, int> index;
    auto ajouterPoint = [&](const Point& p) { index.emplace(p, static_cast<int>(index.size())); };
    for (const auto& e : elements) {
        ajouterPoint(e.pos);
        if (e.type != Type::Masse) ajouterPoint(e.borneB());
    }
    for (const auto& f : fils) { ajouterPoint(f.a); ajouterPoint(f.b); }

    // 2. Les fils relient tous les points qu'ils touchent, les masses sont communes
    UnionFind uf(static_cast<int>(index.size()));
    for (const auto& f : fils)
        for (const auto& [p, i] : index)
            if (surFil(p, f)) uf.unir(i, index[f.a]);

    int masse = -1;
    for (const auto& e : elements) {
        if (e.type != Type::Masse) continue;
        if (masse < 0) masse = index[e.pos];
        else uf.unir(index[e.pos], masse);
    }
    if (masse < 0) { res.erreur = "Ajoute une masse (touche G)"; return res; }

    // 3. Numérotation des noeuds (masse = 0)
    std::map<int, int> numero;
    numero[uf.trouver(masse)] = 0;
    for (const auto& [p, i] : index) {
        auto it = numero.emplace(uf.trouver(i), static_cast<int>(numero.size())).first;
        res.noeuds[p] = it->second;
    }
    const int nbNoeuds = static_cast<int>(numero.size());

    // 4. Chaque noeud doit rejoindre la masse autrement que par une source de courant
    UnionFind chemin(nbNoeuds);
    for (const auto& e : elements)
        if (e.type != Type::Masse && e.type != Type::Courant)
            chemin.unir(res.noeuds[e.pos], res.noeuds[e.borneB()]);
    for (int n = 1; n < nbNoeuds; ++n)
        if (chemin.trouver(n) != chemin.trouver(0)) {
            res.erreur = "Une partie du circuit n'est pas reliee a la masse (fil ou borne en l'air ?)";
            return res;
        }

    // 5. Construction et simulation
    Circuit circuit;
    for (const auto& e : elements) {
        if (e.type == Type::Masse) continue;
        int a = res.noeuds[e.pos], b = res.noeuds[e.borneB()];
        switch (e.type) {
            case Type::Resistance:   circuit.ajouter<Resistance>(a, b, e.valeur); break;
            case Type::Condensateur: circuit.ajouter<Condensateur>(a, b, e.valeur); break;
            case Type::Bobine:       circuit.ajouter<Bobine>(a, b, e.valeur); break;
            case Type::Tension:      circuit.ajouter<SourceTension>(a, b, e.valeur, e.freq); break;
            case Type::Courant:      circuit.ajouter<SourceCourant>(a, b, e.valeur, e.freq); break;
            case Type::Masse:        break;
        }
    }

    res.traces.assign(nbNoeuds, std::vector<double>());
    const double dt = duree / nbPas;
    try {
        for (int k = 0; k < nbPas; ++k) {
            std::vector<double> x = circuit.pas(dt);
            for (int n = 0; n < nbNoeuds; ++n) res.traces[n].push_back(tension(x, n));
        }
    } catch (const std::exception& ex) {
        res.erreur = ex.what();
        res.traces.clear();
    }
    return res;
}