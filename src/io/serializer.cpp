#include "serializer.h"

#include <stdexcept>
#include <vector>

namespace dg::io {

namespace {

void append_component(
    std::string& out,
    const core::Component& component,
    SerializeOptions options
);

void append_math_tokens(
    std::string& out,
    const std::vector<core::MathToken>& tokens,
    SerializeOptions options
) {
    for (const auto& tok : tokens) {
        if (tok.type == core::MathTokenType::Operator) {
            out += tok.op_symbol;
        } else {
            if (tok.component == nullptr) {
                throw std::logic_error("Serializer: MathToken has null component");
            }
            append_component(out, *tok.component, options);
        }
    }
}

void append_component(
    std::string& out,
    const core::Component& component,
    SerializeOptions options
) {
    using namespace dg::core;

    switch (component.get_type()) {
        case ComponentType::NumericConstant: {
            const auto& nc = static_cast<const NumericConstant&>(component);
            out += std::to_string(nc.get_numerator());
            if (nc.get_denominator() != 1) {
                out += '/';
                out += std::to_string(nc.get_denominator());
            }
            return;
        }

        case ComponentType::Constant: {
            const auto& cc = static_cast<const Constant&>(component);
            out += cc.get_letter();
            if (cc.get_power() != 1) {
                out += '^';
                out += std::to_string(cc.get_power());
            }
            return;
        }

        case ComponentType::ReservedConstant: {
            const auto& rc = static_cast<const ReservedConstant&>(component);
            out += rc.get_letter();
            if (rc.get_number() != 0U) {
                out += std::to_string(rc.get_number());
            }
            if (rc.get_power() != 1) {
                out += '^';
                out += std::to_string(rc.get_power());
            }
            if (rc.get_momentum_value() != 0) {
                out += '{';
                out += std::to_string(rc.get_momentum_value());
                out += '}';
            }
            return;
        }

        case ComponentType::ComplexConstant: {
            const auto& cx = static_cast<const ComplexConstant&>(component);
            out += '<';
            append_math_tokens(out, cx.get_numerator(), options);
            out += '>';
            if (cx.has_denominator()) {
                out += "/<";
                append_math_tokens(out, cx.get_denominator(), options);
                out += '>';
            }
            return;
        }

        case ComponentType::Generator: {
            const auto& gen = static_cast<const Generator&>(component);
            out += gen.get_letter();
            for (char c : gen.get_conjugations()) {
                out += c;
            }
            for (const auto& idx : gen.get_indices()) {
                out += (idx.is_up ? '^' : '_');
                out += std::to_string(idx.value);
            }
            return;
        }

        case ComponentType::Momentum: {
            const auto& mom = static_cast<const Momentum&>(component);
            out += mom.get_letter();
            out += '{';
            out += std::to_string(mom.get_momentum_value());
            if (mom.get_power() != 1) {
                out += '^';
                out += std::to_string(mom.get_power());
            }
            out += '}';
            return;
        }

        case ComponentType::DeltaFunction: {
            const auto& delta = static_cast<const DeltaFunction&>(component);
            out += delta.get_letter();
            out += "_{";
            out += std::to_string(delta.get_momentum_value());
            out += "}{";
            if (delta.get_point1() < 10U && delta.get_point2() < 10U) {
                out += std::to_string(delta.get_point1());
                out += std::to_string(delta.get_point2());
            } else {
                out += std::to_string(delta.get_point1());
                out += ',';
                out += std::to_string(delta.get_point2());
            }
            out += '}';
            return;
        }

        case ComponentType::Field: {
            const auto& f = static_cast<const Field&>(component);
            if (options.include_qgraf_id && f.get_qgraf_id().has_value()) {
                out += '[';
                out += std::to_string(*f.get_qgraf_id());
                out += ']';
            }
            out += f.get_letter();
            if (f.get_number() != 0) {
                out += std::to_string(f.get_number());
            }
            for (char c : f.get_conjugations()) {
                out += c;
            }
            // Если точка равна 0, но задан НИЖНИЙ калибровочный индекс, печатаем _0_g,
            // чтобы первое подчеркивание не было прочитано парсером как точка.
            if (f.get_point() != 0U || (f.get_gauge_index() != 0U && !f.is_gauge_up())) {
                out += '_';
                out += std::to_string(f.get_point());
            }
            if (f.get_gauge_index() != 0U) {
                out += (f.is_gauge_up() ? '^' : '_');
                out += std::to_string(f.get_gauge_index());
            }
            if (f.get_momentum_value() != 0) {
                out += '{';
                out += std::to_string(f.get_momentum_value());
                out += '}';
            }
            return;
        }

        case ComponentType::Operator: {
            const auto& op = static_cast<const Operator&>(component);
            if (op.get_argument() == nullptr) {
                throw std::logic_error("Serializer: Operator has null argument");
            }
            out += op.get_letter();
            for (char c : op.get_conjugations()) {
                out += c;
            }
            if (op.get_point() != 0U) {
                out += '_';
                out += std::to_string(op.get_point());
            }
            if (op.get_spinor_down().has_value() || op.get_spinor_up().has_value()) {
                out += '{';
                if (op.get_spinor_down().has_value()) {
                    out += '_';
                    out += std::to_string(*op.get_spinor_down());
                }
                if (op.get_spinor_up().has_value()) {
                    out += '^';
                    out += std::to_string(*op.get_spinor_up());
                }
                out += '}';
            }
            out += '(';
            append_component(out, *op.get_argument(), options);
            out += ')';
            return;
        }
    }

    throw std::logic_error("Serializer: unknown ComponentType");
}

} // namespace

std::string Serializer::to_string(const core::Component& component, SerializeOptions options) {
    std::string result;
    append_component(result, component, options);
    return result;
}

std::string Serializer::to_string(const core::Expression& expression, SerializeOptions options) {
    const auto& comps = expression.get_components();
    std::string result;
    for (size_t i = 0; i < comps.size(); ++i) {
        if (comps[i] == nullptr) {
            throw std::logic_error("Serializer: Expression contains null component");
        }
        if (i > 0) {
            result += '*';
        }
        append_component(result, *comps[i], options);
    }
    return result;
}

std::string Serializer::to_string(const core::Theory& theory, SerializeOptions options) {
    std::string out;
    out += "Type:\n";
    out += to_string(theory.type, options);
    out += '\n';

    if (theory.raw_filter_s.has_value()) {
        out += "FilterS:\n";
        for (const auto& line : *theory.raw_filter_s) {
            out += line;
            out += '\n';
        }
    } else if (theory.filter_s.has_value()) {
        out += "FilterS:\n";
        out += to_string(*theory.filter_s, options);
        out += '\n';
    }

    if (theory.raw_filter_h.has_value()) {
        out += "FilterH:\n";
        for (const auto& line : *theory.raw_filter_h) {
            out += line;
            out += '\n';
        }
    } else if (theory.filter_h.has_value()) {
        out += "FilterH:\n";
        out += to_string(*theory.filter_h, options);
        out += '\n';
    }

    out += "Option:\n";
    for (const auto& opt : theory.options) {
        out += opt;
        out += '\n';
    }

    out += "Loops:\n";
    out += std::to_string(theory.loops);
    out += '\n';

    if (theory.has_order || theory.order > 0) {
        out += "Order:\n";
        out += std::to_string(theory.order);
        out += '\n';
    }

    out += "Propagators:\n";
    for (const auto& prop : theory.propagators) {
        out += to_string(prop.fields, options);
        out += '\n';
        out += to_string(prop.analytical_part, options);
        out += '\n';
    }

    out += "Vertexes:\n";
    for (const auto& vertex : theory.vertexes) {
        out += to_string(vertex.content, options);
        out += '\n';
    }

    return out;
}

} // namespace dg::io
