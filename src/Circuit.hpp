#pragma once
// Moteur de simulation (MNA) - ne dépend pas de SFML
#include <algorithm>
#include <cmath>
#include <memory>
#include <stdexcept>
#include <utility>
#include <vector>

// Système A.x = b. Le noeud 0 est la masse : il n'a ni ligne ni colonne.
struct Systeme {
    int n;
    double t = 0.0; // instant calculé (pour les sources variables)
    std::vector<std::vector<double>> A;
    std::vector<double> b;

    explicit Systeme(int taille)
        : n(taille), A(taille, std::vector<double>(taille, 0.0)), b(taille, 0.0) {}

    void add(int ligne, int col, double v) {   // indices MNA, -1 = masse
        if (ligne >= 0 && col >= 0) A[ligne][col] += v;
    }
    void addB(int ligne, double v) {
        if (ligne >= 0) b[ligne] += v;
    }
    void conductance(int a, int c, double g) { // a, c = numéros de noeuds
        int i = a - 1, j = c - 1;
        add(i, i, g);  add(j, j, g);
        add(i, j, -g); add(j, i, -g);
    }
    void courant(int a, int c, double i) {     // source de courant de a vers c
        addB(a - 1, -i);
        addB(c - 1, i);
    }

    // Pivot de Gauss avec pivot partiel
    std::vector<double> resoudre() {
        for (int k = 0; k < n; ++k) {
            int p = k;
            for (int i = k + 1; i < n; ++i)
                if (std::fabs(A[i][k]) > std::fabs(A[p][k])) p = i;
            if (std::fabs(A[p][k]) < 1e-15)
                throw std::runtime_error("Matrice singuliere : noeud flottant ou boucle de sources");
            std::swap(A[k], A[p]);
            std::swap(b[k], b[p]);
            for (int i = k + 1; i < n; ++i) {
                double f = A[i][k] / A[k][k];
                if (f == 0.0) continue;
                for (int j = k; j < n; ++j) A[i][j] -= f * A[k][j];
                b[i] -= f * b[k];
            }
        }
        std::vector<double> x(n, 0.0);
        for (int i = n - 1; i >= 0; --i) {
            double s = b[i];
            for (int j = i + 1; j < n; ++j) s -= A[i][j] * x[j];
            x[i] = s / A[i][i];
        }
        return x;
    }
};

inline double tension(const std::vector<double>& x, int noeud) {
    return noeud == 0 ? 0.0 : x[noeud - 1];
}

class Composant {
public:
    int a, c; // noeuds de connexion
    Composant(int a_, int c_) : a(a_), c(c_) {}
    virtual ~Composant() = default;
    virtual int nbInconnuesSup() const { return 0; }
    virtual void stamp(Systeme& s, double dt, int indexSup) const = 0;
    virtual void miseAJour(const std::vector<double>&, double /*dt*/) {}
};

class Resistance : public Composant {
    double r;
public:
    Resistance(int a_, int c_, double ohms) : Composant(a_, c_), r(ohms) {}
    void stamp(Systeme& s, double, int) const override { s.conductance(a, c, 1.0 / r); }
};

// Euler implicite : i = (C/dt).v - (C/dt).vPrec
class Condensateur : public Composant {
    double cap, vPrec;
public:
    Condensateur(int a_, int c_, double farads, double v0 = 0.0)
        : Composant(a_, c_), cap(farads), vPrec(v0) {}
    void stamp(Systeme& s, double dt, int) const override {
        double g = cap / dt;
        s.conductance(a, c, g);
        s.courant(c, a, g * vPrec);
    }
    void miseAJour(const std::vector<double>& x, double) override {
        vPrec = tension(x, a) - tension(x, c);
    }
};

// Euler implicite : i = iPrec + (dt/L).v
class Bobine : public Composant {
    double l, iPrec;
public:
    Bobine(int a_, int c_, double henrys, double i0 = 0.0)
        : Composant(a_, c_), l(henrys), iPrec(i0) {}
    void stamp(Systeme& s, double dt, int) const override {
        s.conductance(a, c, dt / l);
        s.courant(a, c, iPrec);
    }
    void miseAJour(const std::vector<double>& x, double dt) override {
        iPrec += (dt / l) * (tension(x, a) - tension(x, c));
    }
};

// Valeur d'une source : continue si freq = 0, sinon sinus d'amplitude "val"
inline double valeurSource(double val, double freq, double t) {
    return freq > 0.0 ? val * std::sin(2.0 * 3.14159265358979323846 * freq * t) : val;
}

// a = borne +, c = borne -. Ajoute une inconnue : le courant de la source.
class SourceTension : public Composant {
    double e, f;
public:
    SourceTension(int plus, int moins, double volts, double freq = 0.0)
        : Composant(plus, moins), e(volts), f(freq) {}
    int nbInconnuesSup() const override { return 1; }
    void stamp(Systeme& s, double, int k) const override {
        s.add(a - 1, k, 1.0);  s.add(k, a - 1, 1.0);
        s.add(c - 1, k, -1.0); s.add(k, c - 1, -1.0);
        s.addB(k, valeurSource(e, f, s.t));
    }
};

// Le courant traverse la source de a vers c (il sort par c)
class SourceCourant : public Composant {
    double i, f;
public:
    SourceCourant(int a_, int c_, double amperes, double freq = 0.0)
        : Composant(a_, c_), i(amperes), f(freq) {}
    void stamp(Systeme& s, double, int) const override {
        s.courant(a, c, valeurSource(i, f, s.t));
    }
};

class Circuit {
    std::vector<std::unique_ptr<Composant>> composants;
    int noeudMax = 0;
    double temps = 0.0;
public:
    template <class T, class... Args>
    T& ajouter(Args&&... args) {
        auto p = std::make_unique<T>(std::forward<Args>(args)...);
        T& ref = *p;
        noeudMax = std::max({noeudMax, ref.a, ref.c});
        composants.push_back(std::move(p));
        return ref;
    }

    // Avance d'un pas dt et renvoie les inconnues
    std::vector<double> pas(double dt) {
        int taille = noeudMax;
        for (const auto& comp : composants) taille += comp->nbInconnuesSup();

        temps += dt;
        Systeme s(taille);
        s.t = temps;
        int index = noeudMax;
        for (const auto& comp : composants) {
            comp->stamp(s, dt, index);
            index += comp->nbInconnuesSup();
        }
        std::vector<double> x = s.resoudre();
        for (auto& comp : composants) comp->miseAJour(x, dt);
        return x;
    }
};