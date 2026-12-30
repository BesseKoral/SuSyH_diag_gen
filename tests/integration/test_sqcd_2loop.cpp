#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <numeric>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <vector>

#include <diagram_generator/generator.h>

#include "adapter/qgraf_runner.h"
#include "core/dictionaries.h"
#include "core/entities.h"
#include "io/qgraf_parser.h"
#include "io/serializer.h"
#include "io/theory_parser.h"
#include "processor/manipulator.h"
#include "support/sqcd_reference_loader.h"

namespace {

using dg::test_support::Rational64;

struct SignedRational {
    std::int64_t num{0};
    std::int64_t den{1};

    void normalize() {
        if (den == 0) {
            throw std::invalid_argument("Нулевой знаменатель в SignedRational");
        }
        if (den < 0) {
            num = -num;
            den = -den;
        }
        if (num == 0) {
            den = 1;
            return;
        }
        const std::int64_t g = std::gcd(num < 0 ? -num : num, den);
        if (g > 1) {
            num /= g;
            den /= g;
        }
    }

    void add(std::int64_t p, std::int64_t q) {
        if (p == 0) {
            return;
        }
        if (q < 0) {
            p = -p;
            q = -q;
        }
        const std::int64_t g_pq = std::gcd(p < 0 ? -p : p, q);
        p /= g_pq;
        q /= g_pq;

        const std::int64_t g = std::gcd(den, q);
        const std::int64_t left_scale = q / g;
        const std::int64_t right_scale = den / g;
        num = num * left_scale + p * right_scale;
        den = den * left_scale;
        normalize();
    }

    bool operator==(const SignedRational& other) const noexcept {
        return num == other.num && den == other.den;
    }
};

std::string conj_to_string(const std::vector<char>& conj) {
    return std::string(conj.begin(), conj.end());
}

struct OpWrap {
    std::string letter;
    std::string conj;
    int point{0};
    int spinor_up{0};
    int spinor_down{0};
};

struct SourceEnd {
    std::vector<OpWrap> ops; // от внешнего оператора к внутреннему
    std::string letter;
    std::string conj;
    int point{0};
    int gauge{0};
    bool gauge_up{true};
    bool odd{false};
};

struct PropPair {
    SourceEnd a;
    SourceEnd b;

    [[nodiscard]] bool is_odd() const noexcept {
        return a.odd != b.odd;
    }
};

struct TGen {
    int adj{0};
    int sub{0};
    int sup{0};
};

struct FGen {
    std::array<int, 3> idx{0, 0, 0};
};

struct ExtField {
    std::string letter;
    std::string conj;
    int point{0};
    int gauge{0};
    bool gauge_up{true};
    int momentum{0};
    bool odd{false};
};

struct ParsedMonomial {
    SignedRational coeff{1, 1};
    int pow_i{0};
    int pow_e{0};
    std::vector<std::string> reserved_consts;
    std::vector<TGen> t_gens;
    std::vector<FGen> f_gens;
    std::vector<ExtField> ext_fields;
    std::vector<PropPair> pairs;
    int max_point{0};
};

SourceEnd extract_source_end(const dg::core::Component& comp, int& max_point) {
    SourceEnd res;
    res.odd = comp.is_grassmann_odd();

    const dg::core::Component* curr = &comp;
    while (curr != nullptr && curr->get_type() == dg::core::ComponentType::Operator) {
        const auto* op = static_cast<const dg::core::Operator*>(curr);
        OpWrap wrap;
        wrap.letter = op->get_letter();
        wrap.conj = conj_to_string(op->get_conjugations());
        wrap.point = static_cast<int>(op->get_point());
        wrap.spinor_up = op->get_spinor_up().value_or(0);
        wrap.spinor_down = op->get_spinor_down().value_or(0);
        max_point = std::max(max_point, wrap.point);
        res.ops.push_back(std::move(wrap));
        curr = op->get_argument();
    }

    if (curr == nullptr || curr->get_type() != dg::core::ComponentType::Field) {
        throw std::runtime_error("Ожидалось поле-источник внутри цепочки операторов");
    }
    const auto* f = static_cast<const dg::core::Field*>(curr);
    if (!f->is_source()) {
        throw std::runtime_error("Внутренняя линия содержит неконвертированное не-источниковое поле: " + f->get_letter());
    }
    res.letter = f->get_letter();
    res.conj = conj_to_string(f->get_conjugations());
    res.point = static_cast<int>(f->get_point());
    res.gauge = static_cast<int>(f->get_gauge_index());
    res.gauge_up = f->is_gauge_up();
    max_point = std::max(max_point, res.point);
    return res;
}

ParsedMonomial extract_parsed_monomial(const dg::core::Expression& expr) {
    ParsedMonomial m;

    struct GrassmannItem {
        bool is_external{false};
        ExtField ext;
        SourceEnd src;
        bool odd{false};
    };
    std::vector<GrassmannItem> seq;

    for (const auto& comp_ptr : expr.get_components()) {
        const dg::core::Component& c = *comp_ptr;
        switch (c.get_type()) {
            case dg::core::ComponentType::NumericConstant: {
                const auto& nc = static_cast<const dg::core::NumericConstant&>(c);
                m.coeff.num *= nc.get_numerator();
                m.coeff.den *= nc.get_denominator();
                m.coeff.normalize();
                break;
            }
            case dg::core::ComponentType::Constant: {
                const auto& cc = static_cast<const dg::core::Constant&>(c);
                if (cc.get_letter() == 'i') {
                    m.pow_i += cc.get_power();
                } else if (cc.get_letter() == 'e') {
                    m.pow_e += cc.get_power();
                } else {
                    throw std::runtime_error("Неожиданная классическая константа в SQCD");
                }
                break;
            }
            case dg::core::ComponentType::ReservedConstant: {
                const auto& rc = static_cast<const dg::core::ReservedConstant&>(c);
                // Игнорируем внутренний импульс {6}/{77} у K2, оставляя только имя, номер и степень
                std::string token(1, rc.get_letter());
                if (rc.get_number() != 0U) {
                    token += std::to_string(rc.get_number());
                }
                if (rc.get_power() != 1) {
                    token += '^' + std::to_string(rc.get_power());
                }
                m.reserved_consts.push_back(std::move(token));
                break;
            }
            case dg::core::ComponentType::Generator: {
                const auto& gen = static_cast<const dg::core::Generator&>(c);
                const auto& idx = gen.get_indices();
                if (gen.get_letter() == 'T') {
                    if (idx.size() != 3U || !idx[0].is_up || idx[1].is_up || !idx[2].is_up) {
                        throw std::runtime_error("Некорректная сигнатура индексов генератора T");
                    }
                    m.t_gens.push_back(TGen{idx[0].value, idx[1].value, idx[2].value});
                } else if (gen.get_letter() == 'f') {
                    if (idx.size() != 3U || !idx[0].is_up || !idx[1].is_up || !idx[2].is_up) {
                        throw std::runtime_error("Некорректная сигнатура индексов структурной константы f");
                    }
                    m.f_gens.push_back(FGen{{idx[0].value, idx[1].value, idx[2].value}});
                } else {
                    throw std::runtime_error("Неожиданный генератор в SQCD");
                }
                break;
            }
            case dg::core::ComponentType::Field: {
                const auto& f = static_cast<const dg::core::Field&>(c);
                if (!f.is_source()) {
                    ExtField ef;
                    ef.letter = f.get_letter();
                    ef.conj = conj_to_string(f.get_conjugations());
                    ef.point = static_cast<int>(f.get_point());
                    ef.gauge = static_cast<int>(f.get_gauge_index());
                    ef.gauge_up = f.is_gauge_up();
                    ef.momentum = f.get_momentum_value();
                    ef.odd = f.is_grassmann_odd();
                    m.max_point = std::max(m.max_point, ef.point);
                    seq.push_back(GrassmannItem{true, std::move(ef), {}, f.is_grassmann_odd()});
                } else {
                    SourceEnd se = extract_source_end(c, m.max_point);
                    const bool odd = se.odd;
                    seq.push_back(GrassmannItem{false, {}, std::move(se), odd});
                }
                break;
            }
            case dg::core::ComponentType::Operator: {
                SourceEnd se = extract_source_end(c, m.max_point);
                const bool odd = se.odd;
                seq.push_back(GrassmannItem{false, {}, std::move(se), odd});
                break;
            }
            default:
                throw std::runtime_error("Неожиданный тип AST-узла в слагаемом SQCD");
        }
    }

    // Приводим степени i к каноническому кольцу {1, i}
    const int mod_i = ((m.pow_i % 4) + 4) % 4;
    if (mod_i == 2 || mod_i == 3) {
        m.coeff.num = -m.coeff.num;
    }
    m.pow_i = (mod_i % 2 == 1) ? 1 : 0;

    std::sort(m.reserved_consts.begin(), m.reserved_consts.end());

    // Вытягиваем внешние поля в порядке возрастания импульса (-1, затем 1) с учетом грассманова знака
    std::vector<int> ext_momenta;
    for (const auto& item : seq) {
        if (item.is_external) {
            ext_momenta.push_back(item.ext.momentum);
        }
    }
    std::sort(ext_momenta.begin(), ext_momenta.end());

    for (int target_mom : ext_momenta) {
        int odd_before = 0;
        for (auto it = seq.begin(); it != seq.end(); ++it) {
            if (it->is_external && it->ext.momentum == target_mom) {
                if (it->odd && (odd_before % 2 != 0)) {
                    m.coeff.num = -m.coeff.num;
                }
                m.ext_fields.push_back(std::move(it->ext));
                seq.erase(it);
                break;
            }
            if (it->odd) {
                ++odd_before;
            }
        }
    }

    if (seq.size() % 2U != 0U) {
        throw std::runtime_error("Нечетное число внутренних источников в слагаемом");
    }
    for (std::size_t k = 0; k < seq.size(); k += 2U) {
        if (seq[k].is_external || seq[k + 1U].is_external) {
            throw std::runtime_error("Неизвлеченное внешнее поле во внутреннем хвосте");
        }
        m.pairs.push_back(PropPair{std::move(seq[k].src), std::move(seq[k + 1U].src)});
    }

    return m;
}

std::string format_source_end_key(
    const SourceEnd& end,
    const std::unordered_map<int, int>& gauge_map,
    const std::unordered_map<int, int>& spinor_map,
    bool allow_masked
) {
    std::string out;
    for (const auto& op : end.ops) {
        out += op.letter;
        out += op.conj;
        out += '_';
        out += std::to_string(op.point);
        if (op.spinor_up != 0 || op.spinor_down != 0) {
            out += '{';
            if (op.spinor_up != 0) {
                out += '^';
                auto it = spinor_map.find(op.spinor_up);
                if (it != spinor_map.end()) {
                    out += std::to_string(it->second);
                } else if (allow_masked) {
                    out += '?';
                } else {
                    throw std::logic_error("Непронумерованный верхний спинорный индекс");
                }
            }
            if (op.spinor_down != 0) {
                out += '_';
                auto it = spinor_map.find(op.spinor_down);
                if (it != spinor_map.end()) {
                    out += std::to_string(it->second);
                } else if (allow_masked) {
                    out += '?';
                } else {
                    throw std::logic_error("Непронумерованный нижний спинорный индекс");
                }
            }
            out += '}';
        }
        out += '(';
    }

    out += end.letter;
    out += end.conj;
    out += '_';
    out += std::to_string(end.point);
    if (end.gauge != 0) {
        out += (end.gauge_up ? '^' : '_');
        auto it = gauge_map.find(end.gauge);
        if (it != gauge_map.end()) {
            out += std::to_string(it->second);
        } else if (allow_masked) {
            out += '?';
        } else {
            throw std::logic_error("Непронумерованный калибровочный индекс источника");
        }
    }

    for (std::size_t i = 0; i < end.ops.size(); ++i) {
        out += ')';
    }
    return out;
}

// Канонизирует одно слагаемое перебором всех V! <= 24 перестановок точек вершин 1..V,
// детерминированным обходом T-цепочек и грассманово-знаковой сортировкой пар пропагаторов.
std::pair<std::string, SignedRational> canonicalize_monomial(const ParsedMonomial& base) {
    if (base.max_point < 1 || base.max_point > 6) {
        throw std::runtime_error("Неожиданное число вершин в слагаемом: " + std::to_string(base.max_point));
    }

    std::vector<int> perm(static_cast<std::size_t>(base.max_point));
    std::iota(perm.begin(), perm.end(), 1);

    std::optional<std::string> best_key;
    int best_sign = 1;

    do {
        int perm_sign = 1;

        std::vector<ExtField> exts = base.ext_fields;
        for (auto& ef : exts) {
            ef.point = perm[static_cast<std::size_t>(ef.point - 1)];
        }

        std::vector<PropPair> pairs = base.pairs;
        for (auto& pr : pairs) {
            pr.a.point = perm[static_cast<std::size_t>(pr.a.point - 1)];
            for (auto& op : pr.a.ops) {
                op.point = perm[static_cast<std::size_t>(op.point - 1)];
            }
            pr.b.point = perm[static_cast<std::size_t>(pr.b.point - 1)];
            for (auto& op : pr.b.ops) {
                op.point = perm[static_cast<std::size_t>(op.point - 1)];
            }
        }

        std::unordered_map<int, int> gauge_map;
        int next_gauge = 1;
        auto assign_g = [&](int old_g) -> int {
            if (old_g == 0) {
                return 0;
            }
            auto [it, inserted] = gauge_map.emplace(old_g, next_gauge);
            if (inserted) {
                ++next_gauge;
            }
            return it->second;
        };

        // 1. Затравка немых калибровочных индексов обходом цепочек генераторов T^a_b^c
        //    от внешнего F#{-1} и внутренних j# в порядке переставленных номеров вершин.
        struct TChainSeed {
            int priority{0};
            int permuted_point{0};
            int start_gauge{0};

            bool operator<(const TChainSeed& other) const noexcept {
                return std::tie(priority, permuted_point) < std::tie(other.priority, other.permuted_point);
            }
        };
        std::vector<TChainSeed> seeds;
        for (const auto& ef : exts) {
            if (ef.letter == "F" && ef.conj == "#") {
                seeds.push_back(TChainSeed{0, ef.point, ef.gauge});
            }
        }
        for (const auto& pr : pairs) {
            if (pr.a.letter == "j" && pr.a.conj == "#") {
                seeds.push_back(TChainSeed{1, pr.a.point, pr.a.gauge});
            }
            if (pr.b.letter == "j" && pr.b.conj == "#") {
                seeds.push_back(TChainSeed{1, pr.b.point, pr.b.gauge});
            }
        }
        std::sort(seeds.begin(), seeds.end());

        std::vector<bool> t_used(base.t_gens.size(), false);
        for (const auto& seed : seeds) {
            int curr = seed.start_gauge;
            assign_g(curr);
            while (true) {
                std::optional<std::size_t> found_idx;
                for (std::size_t i = 0; i < base.t_gens.size(); ++i) {
                    if (!t_used[i] && base.t_gens[i].sub == curr) {
                        found_idx = i;
                        break;
                    }
                }
                if (!found_idx.has_value()) {
                    break;
                }
                t_used[*found_idx] = true;
                const auto& tg = base.t_gens[*found_idx];
                assign_g(tg.adj);
                assign_g(tg.sub);
                assign_g(tg.sup);
                curr = tg.sup;
            }
        }
        for (const auto& ef : exts) {
            assign_g(ef.gauge);
        }

        // 2. Упорядочивание концов внутри каждой пары пропагаторов и пузырьковая сортировка пар
        //    по структурному ключу (с маскировкой еще не засеянных индексов как '?') со строгим
        //    учетом знака антикоммутации нечетных объектов и нечетных пар.
        const std::unordered_map<int, int> empty_spinor_map;
        std::vector<std::pair<std::string, std::string>> masked_pair_keys(pairs.size());
        for (std::size_t i = 0; i < pairs.size(); ++i) {
            std::string ka = format_source_end_key(pairs[i].a, gauge_map, empty_spinor_map, true);
            std::string kb = format_source_end_key(pairs[i].b, gauge_map, empty_spinor_map, true);
            if (kb < ka) {
                if (pairs[i].a.odd && pairs[i].b.odd) {
                    perm_sign = -perm_sign;
                }
                std::swap(pairs[i].a, pairs[i].b);
                std::swap(ka, kb);
            }
            masked_pair_keys[i] = {std::move(ka), std::move(kb)};
        }

        for (std::size_t pass = 0; pass < pairs.size(); ++pass) {
            bool swapped = false;
            for (std::size_t j = 0; j + 1U < pairs.size() - pass; ++j) {
                if (masked_pair_keys[j + 1U] < masked_pair_keys[j]) {
                    if (pairs[j].is_odd() && pairs[j + 1U].is_odd()) {
                        perm_sign = -perm_sign;
                    }
                    std::swap(pairs[j], pairs[j + 1U]);
                    std::swap(masked_pair_keys[j], masked_pair_keys[j + 1U]);
                    swapped = true;
                }
            }
            if (!swapped) {
                break;
            }
        }

        // 3. Донумерация всех оставшихся калибровочных и спинорных индексов
        //    в порядке первого появления в отсортированном списке пар.
        std::unordered_map<int, int> spinor_map;
        int next_spinor = 1;
        auto assign_s = [&](int old_s) -> int {
            if (old_s == 0) {
                return 0;
            }
            auto [it, inserted] = spinor_map.emplace(old_s, next_spinor);
            if (inserted) {
                ++next_spinor;
            }
            return it->second;
        };

        auto assign_end_indices = [&](const SourceEnd& end) {
            for (const auto& op : end.ops) {
                assign_s(op.spinor_up);
                assign_s(op.spinor_down);
            }
            assign_g(end.gauge);
        };
        for (const auto& pr : pairs) {
            assign_end_indices(pr.a);
            assign_end_indices(pr.b);
        }

        // 4. Канонизация антисимметричных структурных констант f^a^b^c с учетом знака Леви-Чивиты
        //    (включая внутренний немой индекс в двойных произведениях f^a^b^c * f^c^d^e).
        std::vector<FGen> f_copy = base.f_gens;
        std::sort(f_copy.begin(), f_copy.end(), [&](const FGen& lhs, const FGen& rhs) {
            std::vector<int> lm;
            std::vector<int> rm;
            for (int x : lhs.idx) {
                if (auto it = gauge_map.find(x); it != gauge_map.end()) lm.push_back(it->second);
            }
            for (int x : rhs.idx) {
                if (auto it = gauge_map.find(x); it != gauge_map.end()) rm.push_back(it->second);
            }
            std::sort(lm.begin(), lm.end());
            std::sort(rm.begin(), rm.end());
            return lm < rm;
        });

        std::vector<std::array<int, 3>> mapped_f;
        mapped_f.reserve(f_copy.size());
        bool zero_f = false;
        for (const auto& fg : f_copy) {
            std::array<int, 3> arr{
                assign_g(fg.idx[0]),
                assign_g(fg.idx[1]),
                assign_g(fg.idx[2])
            };
            // Антисимметричная сортировка 3 индексов Леви-Чивиты
            if (arr[1] < arr[0]) {
                std::swap(arr[0], arr[1]);
                perm_sign = -perm_sign;
            }
            if (arr[2] < arr[1]) {
                std::swap(arr[1], arr[2]);
                perm_sign = -perm_sign;
            }
            if (arr[1] < arr[0]) {
                std::swap(arr[0], arr[1]);
                perm_sign = -perm_sign;
            }
            if (arr[0] == arr[1] || arr[1] == arr[2]) {
                zero_f = true;
            }
            mapped_f.push_back(arr);
        }
        if (zero_f) {
            return {"ZERO", SignedRational{0, 1}};
        }
        std::sort(mapped_f.begin(), mapped_f.end());

        std::vector<std::array<int, 3>> mapped_t;
        mapped_t.reserve(base.t_gens.size());
        for (const auto& tg : base.t_gens) {
            mapped_t.push_back({assign_g(tg.adj), assign_g(tg.sub), assign_g(tg.sup)});
        }
        std::sort(mapped_t.begin(), mapped_t.end());

        // 5. Сборка полной канонической строки монома
        std::ostringstream key;
        if (base.pow_i != 0) {
            key << "i*" ;
        }
        if (base.pow_e != 0) {
            key << "e^" << base.pow_e << '*';
        }
        for (const auto& rc : base.reserved_consts) {
            key << rc << '*';
        }
        for (const auto& tg : mapped_t) {
            key << "T^" << tg[0] << '_' << tg[1] << '^' << tg[2] << '*';
        }
        for (const auto& fg : mapped_f) {
            key << "f^" << fg[0] << '^' << fg[1] << '^' << fg[2] << '*';
        }
        for (const auto& ef : exts) {
            key << ef.letter << ef.conj << '_' << ef.point
                << (ef.gauge_up ? '^' : '_') << gauge_map.at(ef.gauge)
                << '{' << ef.momentum << "}*";
        }
        for (std::size_t i = 0; i < pairs.size(); ++i) {
            key << '['
                << format_source_end_key(pairs[i].a, gauge_map, spinor_map, false)
                << '*'
                << format_source_end_key(pairs[i].b, gauge_map, spinor_map, false)
                << ']';
            if (i + 1U < pairs.size()) {
                key << '*';
            }
        }

        const std::string candidate = key.str();
        if (!best_key.has_value() || candidate < *best_key) {
            best_key = candidate;
            best_sign = perm_sign;
        } else if (candidate == *best_key && perm_sign != best_sign) {
            // Автоморфизм меняет знак монома на противоположный => моном тождественно равен нулю
            return {"ZERO", SignedRational{0, 1}};
        }
    } while (std::next_permutation(perm.begin(), perm.end()));

    SignedRational final_coeff = base.coeff;
    final_coeff.num *= best_sign;
    final_coeff.normalize();
    return {*best_key, final_coeff};
}

std::map<std::string, SignedRational> build_canonical_polynomial(
    const std::vector<dg::core::Expression>& terms
) {
    std::map<std::string, SignedRational> poly;
    for (const auto& expr : terms) {
        const ParsedMonomial parsed = extract_parsed_monomial(expr);
        auto [canon_key, signed_coeff] = canonicalize_monomial(parsed);
        if (signed_coeff.num == 0) {
            continue;
        }
        auto [it, inserted] = poly.emplace(std::move(canon_key), signed_coeff);
        if (!inserted) {
            it->second.add(signed_coeff.num, signed_coeff.den);
            if (it->second.num == 0) {
                poly.erase(it);
            }
        }
    }
    return poly;
}

bool is_valid_sqcd_propagator_source_pair(const SourceEnd& a, const SourceEnd& b) {
    const auto tag_a = a.letter + a.conj;
    const auto tag_b = b.letter + b.conj;
    if (tag_a == "J" && tag_b == "J") return true;
    if ((tag_a == "j#" && tag_b == "j") || (tag_a == "j" && tag_b == "j#")) return true;
    if ((tag_a == "jc|#" && tag_b == "jc") || (tag_a == "jc" && tag_b == "jc|#")) return true;
    if ((tag_a == "jc#" && tag_b == "jc|") || (tag_a == "jc|" && tag_b == "jc#")) return true;
    return false;
}

std::unique_ptr<dg::core::Component> clone_component_without_qgraf_id(const dg::core::Component& comp) {
    if (comp.get_type() == dg::core::ComponentType::Field) {
        const auto& f = static_cast<const dg::core::Field&>(comp);
        auto stripped = std::make_unique<dg::core::Field>(
            f.get_letter(),
            f.get_number(),
            f.get_conjugations(),
            static_cast<int>(f.get_point()),
            static_cast<int>(f.get_gauge_index()),
            f.get_momentum_value(),
            std::nullopt,
            f.is_gauge_up()
        );
        if (f.is_source() && !stripped->is_source()) {
            stripped->convert_to_source();
        }
        return stripped;
    }
    if (comp.get_type() == dg::core::ComponentType::Operator) {
        const auto& op = static_cast<const dg::core::Operator&>(comp);
        std::unique_ptr<dg::core::Component> arg_copy;
        if (op.get_argument() != nullptr) {
            arg_copy = clone_component_without_qgraf_id(*op.get_argument());
        }
        return std::make_unique<dg::core::Operator>(
            op.get_letter(),
            op.get_conjugations(),
            static_cast<int>(op.get_point()),
            op.get_spinor_down(),
            op.get_spinor_up(),
            std::move(arg_copy)
        );
    }
    return comp.clone();
}

dg::core::Expression strip_qgraf_ids(const dg::core::Expression& expr) {
    dg::core::Expression out;
    for (const auto& c : expr.get_components()) {
        out.add_component(clone_component_without_qgraf_id(*c));
    }
    return out;
}

// Проверяет все структурные инварианты и полную знаковую каноническую биекцию 234 == 234 мономов
void verify_full_2loop_sqcd_result(
    const std::vector<dg::processor::MatchedDiagram>& diagrams,
    const dg::test_support::SqcdReferenceData& ref_data
) {
    // 1. Проверка числа топологий и отсутствия пустых диаграмм (в т.ч. d2!)
    ASSERT_EQ(diagrams.size(), 31U);

    std::vector<dg::core::Expression> generated_terms;
    Rational64 gen_abs_sum;

    for (std::size_t idx = 0; idx < diagrams.size(); ++idx) {
        const auto& diag = diagrams[idx];
        EXPECT_EQ(diag.name, "d" + std::to_string(idx + 1U));
        ASSERT_FALSE(diag.terms.empty()) << "Диаграмма " << diag.name << " пуста!";

        for (const auto& term : diag.terms) {
            ASSERT_FALSE(term.get_components().empty());
            ASSERT_EQ(term.get_components()[0]->get_type(), dg::core::ComponentType::NumericConstant);
            const auto* nc = static_cast<const dg::core::NumericConstant*>(term.get_components()[0].get());
            ASSERT_NE(nc->get_numerator(), 0) << "Нулевой коэффициент в " << diag.name;
            gen_abs_sum.add_abs_fraction(nc->get_numerator(), nc->get_denominator());
            generated_terms.push_back(term);
        }
    }

    // Ровно 309 ненулевых слагаемых по всем 31 топологиям
    ASSERT_EQ(generated_terms.size(), 309U);

    // 2. Точное равенство контрольной суммы модулей коэффициентов с эталоном: 158795 / 32768
    Rational64 ref_abs_sum;
    std::vector<dg::core::Expression> reference_exprs;
    reference_exprs.reserve(ref_data.reference_terms.size());
    for (const auto& ref_line : ref_data.reference_terms) {
        const auto [p, q] = dg::test_support::parse_leading_rational(ref_line);
        ref_abs_sum.add_abs_fraction(p, q);
        reference_exprs.push_back(dg::io::ExpressionParser(ref_line, 1).parse_expression());
    }
    ASSERT_EQ(reference_exprs.size(), 306U);
    EXPECT_EQ(gen_abs_sum.num, 158795);
    EXPECT_EQ(gen_abs_sum.den, 32768);
    EXPECT_EQ(gen_abs_sum.num, ref_abs_sum.num);
    EXPECT_EQ(gen_abs_sum.den, ref_abs_sum.den);

    // 3. Проверка жестких структурных инвариантов на каждом из 309 сгенерированных слагаемых
    for (std::size_t t_idx = 0; t_idx < generated_terms.size(); ++t_idx) {
        const auto& term = generated_terms[t_idx];
        const std::string printed = dg::io::Serializer::to_string(term);

        // 3а. 100% AST Round-Trip через Serializer -> ExpressionParser -> Serializer
        EXPECT_EQ(printed.find("Jc"), std::string::npos) << "Утечка старого 'Jc' в слагаемом #" << t_idx << ": " << printed;
        EXPECT_EQ(printed.find("#|"), std::string::npos) << "Неканоническое '#|' в слагаемом #" << t_idx << ": " << printed;

        const dg::core::Expression reparsed = dg::io::ExpressionParser(printed, 1).parse_expression();
        EXPECT_EQ(dg::io::Serializer::to_string(reparsed), printed) << "Сбой Round-Trip на слагаемом #" << t_idx;
        EXPECT_TRUE(strip_qgraf_ids(term).is_structurally_equal(reparsed))
            << "AST не совпадает после Round-Trip на слагаемом #" << t_idx;

        // Проверяем целостность qgraf_id внутри живого AST до сериализации:
        // два внешних поля имеют qgraf_id (-1 и -3), а каждая соседняя внутренняя пара делит один qgraf_id > 0
        dg::core::Expression term_mut_copy = term;
        const auto all_fields = term_mut_copy.get_all_fields_mut();
        ASSERT_GE(all_fields.size(), 4U);
        ASSERT_TRUE(all_fields[0]->get_qgraf_id().has_value());
        ASSERT_TRUE(all_fields[1]->get_qgraf_id().has_value());
        EXPECT_EQ(*all_fields[0]->get_qgraf_id(), -1);
        EXPECT_EQ(*all_fields[1]->get_qgraf_id(), -3);
        for (std::size_t f_i = 2U; f_i + 1U < all_fields.size(); f_i += 2U) {
            ASSERT_TRUE(all_fields[f_i]->get_qgraf_id().has_value());
            ASSERT_TRUE(all_fields[f_i + 1U]->get_qgraf_id().has_value());
            EXPECT_GT(*all_fields[f_i]->get_qgraf_id(), 0);
            EXPECT_EQ(*all_fields[f_i]->get_qgraf_id(), *all_fields[f_i + 1U]->get_qgraf_id())
                << "Нарушено попарное совпадение qgraf_id во внутреннем хвосте: " << printed;
        }

        // 3б. Проверка внешних полей, внутренних источников, спинорных и калибровочных сверток
        const ParsedMonomial m = extract_parsed_monomial(term);
        ASSERT_EQ(m.pow_e, 4) << printed;
        ASSERT_EQ(m.ext_fields.size(), 2U) << printed;

        // Внешние поля строго F#{-1} (верхний фундаментальный индекс) и F{1} (нижний фундаментальный индекс!)
        EXPECT_EQ(m.ext_fields[0].letter, "F");
        EXPECT_EQ(m.ext_fields[0].conj, "#");
        EXPECT_EQ(m.ext_fields[0].momentum, -1);
        EXPECT_TRUE(m.ext_fields[0].gauge_up) << printed;

        EXPECT_EQ(m.ext_fields[1].letter, "F");
        EXPECT_TRUE(m.ext_fields[1].conj.empty());
        EXPECT_EQ(m.ext_fields[1].momentum, 1);
        EXPECT_FALSE(m.ext_fields[1].gauge_up) << "Потерян нижний калибровочный индекс у внешнего F{1}: " << printed;

        // Каждая пара (2k, 2k+1) состоит строго из допустимых источников {j, J, jc} одного из 4 пропагаторов SQCD
        std::map<int, std::pair<int, int>> spinor_up_down_counts; // spinor_idx -> {up_count, down_count}
        std::map<int, std::set<int>> spinor_points;               // spinor_idx -> множество точек вершин
        std::map<int, std::pair<int, int>> fund_up_down_counts;   // fund_gauge -> {up_count, down_count}
        std::map<int, int> adj_counts;                            // adj_gauge  -> count

        auto record_fund = [&](int g, bool is_up) {
            ASSERT_GT(g, 0) << printed;
            if (is_up) {
                ++fund_up_down_counts[g].first;
            } else {
                ++fund_up_down_counts[g].second;
            }
        };
        auto record_adj = [&](int g) {
            ASSERT_GT(g, 0) << printed;
            ++adj_counts[g];
        };

        record_fund(m.ext_fields[0].gauge, m.ext_fields[0].gauge_up);
        record_fund(m.ext_fields[1].gauge, m.ext_fields[1].gauge_up);

        for (const auto& tg : m.t_gens) {
            record_adj(tg.adj);
            record_fund(tg.sub, false);
            record_fund(tg.sup, true);
        }
        for (const auto& fg : m.f_gens) {
            record_adj(fg.idx[0]);
            record_adj(fg.idx[1]);
            record_adj(fg.idx[2]);
        }

        auto check_end = [&](const SourceEnd& end) {
            EXPECT_TRUE(end.letter == "j" || end.letter == "J" || end.letter == "jc")
                << "Неконвертированное внутреннее поле " << end.letter << " в " << printed;
            if (end.letter == "j") {
                if (end.conj == "#") {
                    EXPECT_TRUE(end.gauge_up) << printed;
                } else {
                    EXPECT_TRUE(end.conj.empty()) << printed;
                    EXPECT_FALSE(end.gauge_up) << printed;
                }
                record_fund(end.gauge, end.gauge_up);
            } else {
                EXPECT_TRUE(end.gauge_up) << printed;
                record_adj(end.gauge);
            }

            for (const auto& op : end.ops) {
                if (op.spinor_up != 0) {
                    ++spinor_up_down_counts[op.spinor_up].first;
                    spinor_points[op.spinor_up].insert(op.point);
                }
                if (op.spinor_down != 0) {
                    ++spinor_up_down_counts[op.spinor_down].second;
                    spinor_points[op.spinor_down].insert(op.point);
                }
            }
        };

        for (const auto& pr : m.pairs) {
            EXPECT_TRUE(is_valid_sqcd_propagator_source_pair(pr.a, pr.b))
                << "Недопустимая пара внутренних источников в слагаемом #" << t_idx << ": " << printed;
            check_end(pr.a);
            check_end(pr.b);
        }

        // 3в. Каждый спинорный индекс встречается строго 1 раз сверху {^a} и 1 раз снизу {_a} в ОДНОЙ вершине!
        for (const auto& [s_idx, counts] : spinor_up_down_counts) {
            EXPECT_EQ(counts.first, 1) << "Коллизия верхнего спинорного индекса " << s_idx << " в " << printed;
            EXPECT_EQ(counts.second, 1) << "Коллизия нижнего спинорного индекса " << s_idx << " в " << printed;
            EXPECT_EQ(spinor_points[s_idx].size(), 1U)
                << "Спинорный индекс " << s_idx << " размазан между разными вершинами в " << printed;
        }

        // 3г. Фундаментальные и присоединенные калибровочные индексы не пересекаются и свернуты строго попарно (2 раза)!
        for (const auto& [g_idx, counts] : fund_up_down_counts) {
            EXPECT_EQ(adj_counts.count(g_idx), 0U)
                << "Пересечение фундаментального и присоединенного калибровочного индекса " << g_idx << " в " << printed;
            EXPECT_EQ(counts.first, 1) << "Непарный верхний фундаментальный индекс " << g_idx << " в " << printed;
            EXPECT_EQ(counts.second, 1) << "Непарный нижний фундаментальный индекс " << g_idx << " в " << printed;
        }
        for (const auto& [g_idx, count] : adj_counts) {
            EXPECT_EQ(count, 2) << "Калибровочный индекс " << g_idx << " встретился " << count << " раз вместо 2 в " << printed;
        }
    }

    // 4. Точная знаковая алгебраическая биекция канонических полиномов (234 == 234 мономов, 0 расхождений!)
    const auto gen_poly = build_canonical_polynomial(generated_terms);
    const auto ref_poly = build_canonical_polynomial(reference_exprs);

    EXPECT_EQ(gen_poly.size(), 234U);
    EXPECT_EQ(ref_poly.size(), 234U);

    std::size_t only_in_gen = 0;
    std::size_t only_in_ref = 0;
    std::size_t coeff_mismatches = 0;
    std::ostringstream diff_report;

    for (const auto& [key, gen_c] : gen_poly) {
        auto it = ref_poly.find(key);
        if (it == ref_poly.end()) {
            ++only_in_gen;
            if (only_in_gen <= 5U) {
                diff_report << "\n  [ТОЛЬКО В ГЕНЕРАТОРЕ]: " << gen_c.num << '/' << gen_c.den << " * " << key;
            }
        } else if (!(it->second == gen_c)) {
            ++coeff_mismatches;
            if (coeff_mismatches <= 5U) {
                diff_report << "\n  [РАСХОЖДЕНИЕ КОЭФФИЦИЕНТА]: gen=" << gen_c.num << '/' << gen_c.den
                            << " vs ref=" << it->second.num << '/' << it->second.den << " для " << key;
            }
        }
    }
    for (const auto& [key, ref_c] : ref_poly) {
        if (gen_poly.find(key) == gen_poly.end()) {
            ++only_in_ref;
            if (only_in_ref <= 5U) {
                diff_report << "\n  [ТОЛЬКО В ЭТАЛОНЕ]: " << ref_c.num << '/' << ref_c.den << " * " << key;
            }
        }
    }

    EXPECT_EQ(only_in_gen, 0U) << diff_report.str();
    EXPECT_EQ(only_in_ref, 0U) << diff_report.str();
    EXPECT_EQ(coeff_mismatches, 0U) << diff_report.str();
    EXPECT_EQ(gen_poly, ref_poly);
}

std::optional<std::filesystem::path> find_live_qgraf_for_integration() {
    if (const char* env_exe = std::getenv("DG_QGRAF_EXECUTABLE"); env_exe != nullptr && *env_exe != '\0') {
        return dg::adapter::QgrafConfig::find_qgraf_executable(std::filesystem::path(env_exe));
    }
    if (auto found = dg::adapter::QgrafConfig::find_qgraf_executable(); found.has_value()) {
        return found;
    }
#ifdef DG_DEFAULT_QGRAF_EXECUTABLE
    if (std::string_view(DG_DEFAULT_QGRAF_EXECUTABLE).size() > 0U) {
        if (auto found = dg::adapter::QgrafConfig::find_qgraf_executable(DG_DEFAULT_QGRAF_EXECUTABLE);
            found.has_value()) {
            return found;
        }
    }
#endif
    const std::filesystem::path local_dev_qgraf("/home/korkal/programming/Science/qgraf-3.6.10/a.out");
    return dg::adapter::QgrafConfig::find_qgraf_executable(local_dev_qgraf);
}

// ============================================================================
// Пункт 4.5 (Уровень Б, офлайн): Полная математическая сверка всех 31 топологий
//            из фикстуры output.txt с эталоном '2 петли SQCD (1).txt' (234 == 234)
// ============================================================================

TEST(Sqcd2LoopIntegration, OfflineFixtureMatchesAll306ReferenceTermsWithExactSignedBijection) {
    const auto ref_data = dg::test_support::load_sqcd_2loop_reference();
    const dg::core::Theory theory = dg::io::TheoryParser(ref_data.theory_input).parse();

    const std::string qgraf_raw = dg::test_support::read_file_utf8(
        dg::test_support::test_data_dir() / "debug_qgraf_files" / "output.txt"
    );
    const auto void_diagrams = dg::io::QgrafParser(qgraf_raw).parse();

    dg::processor::Manipulator manipulator;
    const auto diagrams = manipulator.process(theory, void_diagrams);

    verify_full_2loop_sqcd_result(diagrams, ref_data);
}

// ============================================================================
// Пункт 4.5 (Уровень Б, live): Сквозной прогон TheoryParser -> QgrafRunner ->
//            QgrafParser -> Manipulator -> Serializer против эталона SQCD
// ============================================================================

TEST(Sqcd2LoopIntegration, LiveQgrafEndToEndMatchesAll306ReferenceTermsWithExactSignedBijection) {
    const auto qgraf_exe = find_live_qgraf_for_integration();
    if (!qgraf_exe.has_value()) {
        GTEST_SKIP() << "Локальный бинарник QGRAF не найден — сквозной live-тест SQCD пропущен.";
    }

    const auto ref_data = dg::test_support::load_sqcd_2loop_reference();
    const dg::core::Theory theory = dg::io::TheoryParser(ref_data.theory_input).parse();

    const auto ws_dir = std::filesystem::temp_directory_path() / "dg_sqcd_2loop_live_ws";
    dg::adapter::QgrafConfig cfg;
    cfg.executable_path = *qgraf_exe;
    cfg.workspace_dir = ws_dir;
    cfg.cleanup_after_run = true;

    const dg::adapter::QgrafRunner runner(cfg);
    const std::string qgraf_raw = runner.generate_diagrams(theory);
    const auto void_diagrams = dg::io::QgrafParser(qgraf_raw).parse();

    dg::processor::Manipulator manipulator;
    const auto diagrams = manipulator.process(theory, void_diagrams);

    verify_full_2loop_sqcd_result(diagrams, ref_data);
}

// ============================================================================
// Пункт 5.4: Сквозной вызов публичного фасада dg::DiagramGenerator::generate_from_string
//            на живом qgraf-3.6.10 со полной знаковой биекцией 234 == 234 мономов
// ============================================================================

TEST(Sqcd2LoopIntegration, PublicGeneratorFacadeMatchesAll306ReferenceTermsWithExactSignedBijection) {
    const auto qgraf_exe = find_live_qgraf_for_integration();
    if (!qgraf_exe.has_value()) {
        GTEST_SKIP() << "Локальный бинарник QGRAF не найден — сквозной тест фасада SQCD пропущен.";
    }

    const auto ref_data = dg::test_support::load_sqcd_2loop_reference();

    dg::GeneratorConfig cfg;
    cfg.qgraf_executable = *qgraf_exe;
    cfg.workspace_dir = std::filesystem::temp_directory_path() / "dg_sqcd_2loop_facade_ws";
    cfg.cleanup_workspace = true;

    const dg::DiagramGenerator generator(cfg);
    const dg::GenerationResult result = generator.generate_from_string(ref_data.theory_input);

    ASSERT_EQ(result.diagrams.size(), 31U);
    ASSERT_EQ(result.total_terms, 309U);

    std::vector<dg::processor::MatchedDiagram> adapted;
    adapted.reserve(result.diagrams.size());
    for (const auto& gd : result.diagrams) {
        ASSERT_EQ(gd.terms.size(), gd.serialized_terms.size());
        for (std::size_t i = 0; i < gd.terms.size(); ++i) {
            EXPECT_EQ(dg::io::Serializer::to_string(gd.terms[i]), gd.serialized_terms[i]);
        }
        dg::processor::MatchedDiagram md;
        md.name = gd.name;
        md.symmetry_factor = gd.symmetry_factor;
        md.terms = gd.terms;
        adapted.push_back(std::move(md));
    }

    verify_full_2loop_sqcd_result(adapted, ref_data);
}

} // namespace
