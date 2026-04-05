#include "core/entities.h"
#include <utility>
#include <string>
#include <vector>
#include <set>
#include <optional>
#include <memory>
#include <stdexcept>

namespace dg::core {

// Конструктор
// Передаем letter по значению и используем std::move для избежания лишнего копирования строки.
FocgmTerm::FocgmTerm(std::string letter, TermCategory category)
    : letterValue(std::move(letter)), 
      categoryType(category) {}

// Геттер для буквы
const std::string& FocgmTerm::get_letter() const {
    return letterValue;
}

// Геттер для категории
TermCategory FocgmTerm::get_category() const {
    return categoryType;
}

// Конструктор FieldTerm
// Вызываем конструктор базового класса FocgmTerm и инициализируем поля.
// Используем std::move для conjugations, чтобы избежать лишнего копирования множества.
FieldTerm::FieldTerm(std::string letter, 
                     TermCategory category, 
                     int num, 
                     std::set<char> conj,
                     int point, 
                     int lorenz, 
                     int momentum)
    : FocgmTerm(std::move(letter), category),
      numerationValue(num),
      conjugations(std::move(conj)),
      pointIndex(point),
      lorenzIndex(lorenz),
      momentumValue(momentum) {}

// Геттеры
int FieldTerm::get_numeration() const {
    return numerationValue;
}

const std::set<char>& FieldTerm::get_conjugations() const {
    return conjugations;
}

int FieldTerm::get_point() const {
    return pointIndex;
}

int FieldTerm::get_lorenz_index() const {
    return lorenzIndex;
}

int FieldTerm::get_momentum() const {
    return momentumValue;
}

// Пока что заглушка
std::string FieldTerm::to_string() const {
    return "Заглушка"; // TODO: Заглушка для будущего преобразования в формат Qgraf
}

// ==========================================
// GeneratorTerm (Генераторы)
// ==========================================
GeneratorTerm::GeneratorTerm(std::string letter, std::vector<int> lower, std::vector<int> upper)
    : FocgmTerm(std::move(letter), TermCategory::Generator),
      lowerIndices(std::move(lower)),
      upperIndices(std::move(upper)) {}

const std::vector<int>& GeneratorTerm::get_lower_indices() const {
    return lowerIndices;
}

const std::vector<int>& GeneratorTerm::get_upper_indices() const {
    return upperIndices;
}

std::string GeneratorTerm::to_string() const {
    return ""; // TODO: Заглушка для будущего преобразования в формат Qgraf
}


// ==========================================
// ConstantTerm (Константы)
// ==========================================
ConstantTerm::ConstantTerm(std::string letter, std::optional<int> num, 
                           std::optional<int> power, std::optional<int> momentum)
    : FocgmTerm(std::move(letter), TermCategory::Constant),
      numerationValue(num),
      powerValue(power),
      momentumValue(momentum) {}

std::optional<int> ConstantTerm::get_numeration() const {
    return numerationValue;
}

std::optional<int> ConstantTerm::get_power() const {
    return powerValue;
}

std::optional<int> ConstantTerm::get_momentum() const {
    return momentumValue;
}

std::string ConstantTerm::to_string() const {
    return ""; // TODO: Заглушка для будущего преобразования в формат Qgraf
}


// ==========================================
// FractionTerm (Численные дроби и коэффициенты)
// ==========================================
FractionTerm::FractionTerm(int num, int den)
    : FocgmTerm("", TermCategory::Fraction), // У числа нет буквы, передаем пустую строку
      numerator(num),
      denominator(den) {
    // Защита от деления на ноль на этапе создания узла дерева
    if (den == 0) {
        throw std::invalid_argument("Знаменатель не может быть нулем!");
    }
}

int FractionTerm::get_numerator() const {
    return numerator;
}

int FractionTerm::get_denominator() const {
    return denominator;
}

std::string FractionTerm::to_string() const {
    return ""; // TODO: Заглушка для будущего преобразования в формат Qgraf
}


// ==========================================
// OperatorTerm (Операторы)
// ==========================================
OperatorTerm::OperatorTerm(std::string letter, TermCategory category, 
                           std::set<char> conj, int point, 
                           std::optional<int> spinLow, std::optional<int> spinUp, 
                           std::shared_ptr<FocgmTerm> arg)
    : FocgmTerm(std::move(letter), category),
      conjugations(std::move(conj)),
      pointIndex(point),
      spinorLower(spinLow),
      spinorUpper(spinUp),
      argument(std::move(arg)) {}

const std::set<char>& OperatorTerm::get_conjugations() const {
    return conjugations;
}

int OperatorTerm::get_point() const {
    return pointIndex;
}

std::optional<int> OperatorTerm::get_spinor_lower() const {
    return spinorLower;
}

std::optional<int> OperatorTerm::get_spinor_upper() const {
    return spinorUpper;
}

std::shared_ptr<FocgmTerm> OperatorTerm::get_argument() const {
    return argument;
}

std::string OperatorTerm::to_string() const {
    return ""; // TODO: Заглушка для будущего преобразования в формат Qgraf
}


// ==========================================
// MomentumTerm (Импульсы)
// ==========================================
MomentumTerm::MomentumTerm(std::string letter, int momentum, int power)
    : FocgmTerm(std::move(letter), TermCategory::Momentum),
      momentumValue(momentum),
      powerValue(power) {}

int MomentumTerm::get_momentum() const {
    return momentumValue;
}

int MomentumTerm::get_power() const {
    return powerValue;
}

std::string MomentumTerm::to_string() const {
    return ""; // TODO: Заглушка для будущего преобразования в формат Qgraf
}


// ==========================================
// DeltaFunctionTerm (Дельта-функции)
// ==========================================
DeltaFunctionTerm::DeltaFunctionTerm(std::string letter, int momentum, int p1, int p2)
    : FocgmTerm(std::move(letter), TermCategory::DeltaFunction),
      momentumValue(momentum),
      point1(p1),
      point2(p2) {}

int DeltaFunctionTerm::get_momentum() const {
    return momentumValue;
}

int DeltaFunctionTerm::get_point1() const {
    return point1;
}

int DeltaFunctionTerm::get_point2() const {
    return point2;
}

std::string DeltaFunctionTerm::to_string() const {
    return ""; // TODO: Заглушка для будущего преобразования в формат Qgraf
}



// ==========================================
// Propagator (Пропагаторы)
// ==========================================
Propagator::Propagator(Sentence fields, Sentence expression)
    : fieldsProduct(std::move(fields)),
      mathExpression(std::move(expression)) {}

const Sentence& Propagator::get_fields_product() const {
    return fieldsProduct;
}

const Sentence& Propagator::get_expression() const {
    return mathExpression;
}


// ==========================================
// Vertex (Вершины)
// ==========================================
Vertex::Vertex(Sentence expression)
    : vertexExpression(std::move(expression)) {}

const Sentence& Vertex::get_expression() const {
    return vertexExpression;
}


// ==========================================
// ProcessType (Входящие и выходящие линии)
// ==========================================
ProcessType::ProcessType(Sentence processLines)
    : lines(std::move(processLines)) {}

const Sentence& ProcessType::get_all_lines() const {
    return lines;
}

Sentence ProcessType::get_incoming_lines() const {
    Sentence incoming;
    for (const auto& term : lines) {
        // Проверка на nullptr (term) перед вызовом методов
        if (term && term->get_category() == TermCategory::Field) {
            // Безопасное приведение типов
            auto fieldTerm = std::static_pointer_cast<FieldTerm>(term);
            if (fieldTerm->get_momentum() < 0) {
                incoming.push_back(term);
            }
        }
    }
    return incoming;
}

Sentence ProcessType::get_outgoing_lines() const {
    Sentence outgoing;
    for (const auto& term : lines) {
        // Проверка на nullptr (term) перед вызовом методов
        if (term && term->get_category() == TermCategory::Field) {
            auto fieldTerm = std::static_pointer_cast<FieldTerm>(term);
            if (fieldTerm->get_momentum() > 0) {
                outgoing.push_back(term);
            }
        }
    }
    return outgoing;
}

// ==========================================
// Theory (Глобальный контейнер)
// ==========================================

// Конструктор по умолчанию
// Инициализируем theoryType пустым предложением, а числа нулями
Theory::Theory() 
    : theoryType(Sentence{}), 
      loopsCount(0), 
      orderValue(0) {}

// Сеттеры
void Theory::set_type(ProcessType type) {
    theoryType = std::move(type);
}

void Theory::set_filter_s(std::string filter) {
    filterS = std::move(filter);
}

void Theory::set_filter_h(std::string filter) {
    filterH = std::move(filter);
}

void Theory::add_option(std::string option) {
    configOptions.push_back(std::move(option));
}

void Theory::set_loops(int loops) {
    loopsCount = loops;
}

void Theory::set_order(int order) {
    orderValue = order;
}

void Theory::add_propagator(Propagator prop) {
    theoryPropagators.push_back(std::move(prop));
}

void Theory::add_vertex(Vertex vert) {
    theoryVertexes.push_back(std::move(vert));
}

// Геттеры
const ProcessType& Theory::get_type() const {
    return theoryType;
}

int Theory::get_loops() const {
    return loopsCount;
}

int Theory::get_order() const {
    return orderValue;
}

const std::vector<Propagator>& Theory::get_propagators() const {
    return theoryPropagators;
}

const std::vector<Vertex>& Theory::get_vertexes() const {
    return theoryVertexes;
}

} // namespace dg::core