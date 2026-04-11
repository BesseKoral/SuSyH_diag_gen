#include "entities.h"
#include <numeric>   // Для std::gcd
#include <stdexcept>
#include <tuple>     // Для удобного сравнения полей

namespace dg::core {

// ============================================================================
// COMPONENT
// ============================================================================
void Component::set_qgraf_id(int id) noexcept {
    qgraf_id_ = id;
}

std::optional<int> Component::get_qgraf_id() const noexcept {
    return qgraf_id_;
}

// ============================================================================
// EXPRESSION
// ============================================================================
Expression::Expression(const Expression& other) {
    components_.reserve(other.components_.size());
    for (const auto& comp : other.components_) {
        components_.push_back(comp->clone());
    }
}

Expression& Expression::operator=(const Expression& other) {
    if (this != &other) {
        components_.clear();
        components_.reserve(other.components_.size());
        for (const auto& comp : other.components_) {
            components_.push_back(comp->clone());
        }
    }
    return *this;
}

void Expression::add_component(std::unique_ptr<Component> comp) {
    if (comp) {
        components_.push_back(std::move(comp));
    }
}

const std::vector<std::unique_ptr<Component>>& Expression::get_components() const noexcept {
    return components_;
}

std::vector<std::unique_ptr<Component>>& Expression::get_components_mut() noexcept {
    return components_;
}

// ============================================================================
// 1. FIELD
// ============================================================================
Field::Field(char letter, int number, std::vector<char> conjugations, int point, 
             int gauge_index, std::string momentum)
    : letter_(letter), number_(number), conjugations_(std::move(conjugations)),
      point_(point), gauge_index_(gauge_index), momentum_(std::move(momentum)),
      is_source_(false) {}

ComponentType Field::get_type() const noexcept { return ComponentType::Field; }

std::unique_ptr<Component> Field::clone() const {
    auto copy = std::make_unique<Field>(letter_, number_, conjugations_, point_, gauge_index_, momentum_);
    copy->is_source_ = is_source_;
    if (get_qgraf_id()) copy->set_qgraf_id(*get_qgraf_id());
    return copy;
}

bool Field::is_grassmann_odd() const noexcept {
    // F - фермионы, C - духи, j - источники фермионов
    return letter_ == 'F' || letter_ == 'C' || letter_ == 'j';
}

char Field::get_letter() const noexcept { return letter_; }

bool Field::has_conjugation(char type) const noexcept {
    return std::find(conjugations_.begin(), conjugations_.end(), type) != conjugations_.end();
}

const std::vector<char>& Field::get_conjugations() const noexcept {
    return conjugations_;
}

void Field::add_conjugation(char type) {
    if (!has_conjugation(type)) {
        conjugations_.push_back(type);
    }
}

void Field::remove_conjugation(char type) noexcept {
    auto it = std::find(conjugations_.begin(), conjugations_.end(), type);
    if (it != conjugations_.end()) {
        conjugations_.erase(it);
    }
}

void Field::clear_conjugations() noexcept {
    conjugations_.clear();
}

void Field::convert_to_source() noexcept {
    if (letter_ == 'F') letter_ = 'j';
    else if (letter_ == 'V') letter_ = 'J';
    // Можно добавить другие замены при необходимости
    is_source_ = true;
}

bool Field::is_structurally_equal(const Component& other) const {
    if (other.get_type() != ComponentType::Field) return false;
    const auto& o = static_cast<const Field&>(other);
    return letter_ == o.letter_ && number_ == o.number_ &&
           conjugations_ == o.conjugations_ && point_ == o.point_ &&
           gauge_index_ == o.gauge_index_ && momentum_ == o.momentum_ &&
           is_source_ == o.is_source_;
}

// ============================================================================
// 2. OPERATOR
// ============================================================================
Operator::Operator(char letter, std::vector<char> conjugations, int point,
                   std::optional<int> spinor_index_down, std::optional<int> spinor_index_up,
                   std::unique_ptr<Component> argument)
    : letter_(letter), conjugations_(std::move(conjugations)), point_(point),
      spinor_index_down_(spinor_index_down), spinor_index_up_(spinor_index_up),
      argument_(std::move(argument)) {}

Operator::Operator(const Operator& other)
    : Component(other), letter_(other.letter_), conjugations_(other.conjugations_),
      point_(other.point_), spinor_index_down_(other.spinor_index_down_),
      spinor_index_up_(other.spinor_index_up_),
      argument_(other.argument_ ? other.argument_->clone() : nullptr) {}

Operator& Operator::operator=(const Operator& other) {
    if (this != &other) {
        Component::operator=(other);
        letter_ = other.letter_;
        conjugations_ = other.conjugations_;
        point_ = other.point_;
        spinor_index_down_ = other.spinor_index_down_;
        spinor_index_up_ = other.spinor_index_up_;
        argument_ = other.argument_ ? other.argument_->clone() : nullptr;
    }
    return *this;
}

ComponentType Operator::get_type() const noexcept { return ComponentType::Operator; }

std::unique_ptr<Component> Operator::clone() const {
    auto copy = std::make_unique<Operator>(*this); // Используем конструктор копирования
    if (get_qgraf_id()) copy->set_qgraf_id(*get_qgraf_id());
    return copy;
}

bool Operator::is_grassmann_odd() const noexcept {
    // Оператор D сам по себе не меняет грассманову четность, 
    // она определяется его аргументом (полем внутри)
    return argument_ ? argument_->is_grassmann_odd() : false;
}

Component* Operator::get_argument() const noexcept {
    return argument_.get();
}

bool Operator::has_conjugation(char type) const noexcept {
    return std::find(conjugations_.begin(), conjugations_.end(), type) != conjugations_.end();
}

const std::vector<char>& Operator::get_conjugations() const noexcept { return conjugations_; }

void Operator::add_conjugation(char type) {
    if (!has_conjugation(type)) conjugations_.push_back(type);
}

void Operator::remove_conjugation(char type) noexcept {
    auto it = std::find(conjugations_.begin(), conjugations_.end(), type);
    if (it != conjugations_.end()) conjugations_.erase(it);
}

void Operator::clear_conjugations() noexcept { conjugations_.clear(); }

bool Operator::is_structurally_equal(const Component& other) const {
    if (other.get_type() != ComponentType::Operator) return false;
    const auto& o = static_cast<const Operator&>(other);
    
    bool args_equal = false;
    if (argument_ && o.argument_) {
        args_equal = argument_->is_structurally_equal(*o.argument_);
    } else if (!argument_ && !o.argument_) {
        args_equal = true;
    }

    return letter_ == o.letter_ && conjugations_ == o.conjugations_ &&
           point_ == o.point_ && spinor_index_down_ == o.spinor_index_down_ &&
           spinor_index_up_ == o.spinor_index_up_ && args_equal;
}

// ============================================================================
// 3. CONSTANT
// ============================================================================
Constant::Constant(char letter, int power) : letter_(letter), power_(power) {}

ComponentType Constant::get_type() const noexcept { return ComponentType::Constant; }

std::unique_ptr<Component> Constant::clone() const {
    auto copy = std::make_unique<Constant>(letter_, power_);
    if (get_qgraf_id()) copy->set_qgraf_id(*get_qgraf_id());
    return copy;
}

bool Constant::is_grassmann_odd() const noexcept { return false; }

bool Constant::is_structurally_equal(const Component& other) const {
    if (other.get_type() != ComponentType::Constant) return false;
    const auto& o = static_cast<const Constant&>(other);
    return letter_ == o.letter_ && power_ == o.power_;
}

// ============================================================================
// 4. GENERATOR
// ============================================================================
Generator::Generator(char letter, std::vector<int> up_indices, std::vector<int> down_indices)
    : letter_(letter), up_indices_(std::move(up_indices)), down_indices_(std::move(down_indices)) {}

ComponentType Generator::get_type() const noexcept { return ComponentType::Generator; }

std::unique_ptr<Component> Generator::clone() const {
    auto copy = std::make_unique<Generator>(letter_, up_indices_, down_indices_);
    if (get_qgraf_id()) copy->set_qgraf_id(*get_qgraf_id());
    return copy;
}

bool Generator::is_grassmann_odd() const noexcept { return false; }

bool Generator::is_structurally_equal(const Component& other) const {
    if (other.get_type() != ComponentType::Generator) return false;
    const auto& o = static_cast<const Generator&>(other);
    return letter_ == o.letter_ && up_indices_ == o.up_indices_ && down_indices_ == o.down_indices_;
}

// ============================================================================
// 5. RESERVED CONSTANT
// ============================================================================
ReservedConstant::ReservedConstant(char letter, int number, std::string momentum)
    : letter_(letter), number_(number), momentum_(std::move(momentum)) {}

ComponentType ReservedConstant::get_type() const noexcept { return ComponentType::ReservedConstant; }

std::unique_ptr<Component> ReservedConstant::clone() const {
    auto copy = std::make_unique<ReservedConstant>(letter_, number_, momentum_);
    if (get_qgraf_id()) copy->set_qgraf_id(*get_qgraf_id());
    return copy;
}

bool ReservedConstant::is_grassmann_odd() const noexcept { return false; }

bool ReservedConstant::is_structurally_equal(const Component& other) const {
    if (other.get_type() != ComponentType::ReservedConstant) return false;
    const auto& o = static_cast<const ReservedConstant&>(other);
    return letter_ == o.letter_ && number_ == o.number_ && momentum_ == o.momentum_;
}

// ============================================================================
// 6. MOMENTUM
// ============================================================================
Momentum::Momentum(char letter, std::string momentum_val, int power)
    : letter_(letter), momentum_val_(std::move(momentum_val)), power_(power) {}

ComponentType Momentum::get_type() const noexcept { return ComponentType::Momentum; }

std::unique_ptr<Component> Momentum::clone() const {
    auto copy = std::make_unique<Momentum>(letter_, momentum_val_, power_);
    if (get_qgraf_id()) copy->set_qgraf_id(*get_qgraf_id());
    return copy;
}

bool Momentum::is_grassmann_odd() const noexcept { return false; }

bool Momentum::is_structurally_equal(const Component& other) const {
    if (other.get_type() != ComponentType::Momentum) return false;
    const auto& o = static_cast<const Momentum&>(other);
    return letter_ == o.letter_ && momentum_val_ == o.momentum_val_ && power_ == o.power_;
}

// ============================================================================
// 7. DELTA FUNCTION
// ============================================================================
DeltaFunction::DeltaFunction(char letter, std::string momentum, int point1, int point2)
    : letter_(letter), momentum_(std::move(momentum)), point1_(point1), point2_(point2) {}

ComponentType DeltaFunction::get_type() const noexcept { return ComponentType::DeltaFunction; }

std::unique_ptr<Component> DeltaFunction::clone() const {
    auto copy = std::make_unique<DeltaFunction>(letter_, momentum_, point1_, point2_);
    if (get_qgraf_id()) copy->set_qgraf_id(*get_qgraf_id());
    return copy;
}

bool DeltaFunction::is_grassmann_odd() const noexcept { return false; }

bool DeltaFunction::is_structurally_equal(const Component& other) const {
    if (other.get_type() != ComponentType::DeltaFunction) return false;
    const auto& o = static_cast<const DeltaFunction&>(other);
    return letter_ == o.letter_ && momentum_ == o.momentum_ && point1_ == o.point1_ && point2_ == o.point2_;
}

// ============================================================================
// 8. COMPLEX CONSTANT
// ============================================================================
ComplexConstant::ComplexConstant(std::string numerator, std::optional<std::string> denominator)
    : numerator_(std::move(numerator)), denominator_(std::move(denominator)) {}

ComponentType ComplexConstant::get_type() const noexcept { return ComponentType::ComplexConstant; }

std::unique_ptr<Component> ComplexConstant::clone() const {
    auto copy = std::make_unique<ComplexConstant>(numerator_, denominator_);
    if (get_qgraf_id()) copy->set_qgraf_id(*get_qgraf_id());
    return copy;
}

bool ComplexConstant::is_grassmann_odd() const noexcept { return false; }

bool ComplexConstant::is_structurally_equal(const Component& other) const {
    if (other.get_type() != ComponentType::ComplexConstant) return false;
    const auto& o = static_cast<const ComplexConstant&>(other);
    return numerator_ == o.numerator_ && denominator_ == o.denominator_;
}

// ============================================================================
// 9. NUMERIC CONSTANT
// ============================================================================
NumericConstant::NumericConstant(int numerator, int denominator) 
    : numerator_(numerator), denominator_(denominator) {
    if (denominator_ == 0) throw std::invalid_argument("Denominator cannot be zero");
    
    // Сразу упрощаем дробь
    int g = std::gcd(numerator_, denominator_);
    numerator_ /= g;
    denominator_ /= g;
    
    // Знаменатель всегда должен быть положительным
    if (denominator_ < 0) {
        numerator_ = -numerator_;
        denominator_ = -denominator_;
    }
}

ComponentType NumericConstant::get_type() const noexcept { return ComponentType::NumericConstant; }

std::unique_ptr<Component> NumericConstant::clone() const {
    auto copy = std::make_unique<NumericConstant>(numerator_, denominator_);
    if (get_qgraf_id()) copy->set_qgraf_id(*get_qgraf_id());
    return copy;
}

bool NumericConstant::is_grassmann_odd() const noexcept { return false; }

int NumericConstant::get_numerator() const noexcept { return numerator_; }
int NumericConstant::get_denominator() const noexcept { return denominator_; }

void NumericConstant::multiply_by(const NumericConstant& other) noexcept {
    numerator_ *= other.numerator_;
    denominator_ *= other.denominator_;
    
    int g = std::gcd(numerator_, denominator_);
    numerator_ /= g;
    denominator_ /= g;
    
    if (denominator_ < 0) {
        numerator_ = -numerator_;
        denominator_ = -denominator_;
    }
}

void NumericConstant::multiply_by(int multiplier) noexcept {
    numerator_ *= multiplier;
    
    int g = std::gcd(numerator_, denominator_);
    numerator_ /= g;
    denominator_ /= g;
    
    if (denominator_ < 0) {
        numerator_ = -numerator_;
        denominator_ = -denominator_;
    }
}

bool NumericConstant::is_structurally_equal(const Component& other) const {
    if (other.get_type() != ComponentType::NumericConstant) return false;
    const auto& o = static_cast<const NumericConstant&>(other);
    return numerator_ == o.numerator_ && denominator_ == o.denominator_;
}

} // namespace dg::core