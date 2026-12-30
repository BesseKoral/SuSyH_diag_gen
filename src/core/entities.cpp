#include "entities.h"
#include <numeric>   // Для std::gcd
#include <stdexcept>
#include <tuple>     // Для удобного сравнения полей
#include <algorithm> // Для std::find
#include <cmath>     // Для std::abs



namespace dg::core {

// Вспомогательная функция для глубокого сравнения потока токенов MathToken.
// Прячем её в анонимном пространстве имен, чтобы она не "светилась" вне этого файла.
namespace {
    bool are_tokens_equal(const std::vector<MathToken>& a, const std::vector<MathToken>& b) {
        if (a.size() != b.size()) return false;
        for (size_t i = 0; i < a.size(); ++i) {
            if (a[i].type != b[i].type) return false;
            
            if (a[i].type == MathTokenType::Operator) {
                if (a[i].op_symbol != b[i].op_symbol) return false;
            } else {
                // Если это компоненты, рекурсивно вызываем их структурное сравнение
                if (!a[i].component || !b[i].component) return false; // Защита от nullptr
                if (!a[i].component->is_structurally_equal(*b[i].component)) return false;
            }
        }
        return true;
    }

    std::vector<int> factorize_momentum(int momentum_val) {
        std::vector<int> factors;
        int temp = std::abs(momentum_val);
        if (temp > 1) {
            for (int i = 2; i * i <= temp; ++i) {
                while (temp % i == 0) {
                    factors.push_back(i);
                    temp /= i;
                }
            }
            if (temp > 1) {
                factors.push_back(temp);
            }
        }
        return factors;
    }

    int conjugation_rank(char c) noexcept {
        if (c == '|') return 0;
        if (c == '#') return 1;
        return 2 + static_cast<int>(static_cast<unsigned char>(c));
    }

    void normalize_conjugations(std::vector<char>& conjs) {
        std::sort(conjs.begin(), conjs.end(), [](char a, char b) noexcept {
            return conjugation_rank(a) < conjugation_rank(b);
        });
        conjs.erase(std::unique(conjs.begin(), conjs.end()), conjs.end());
    }

    unsigned int shift_positive_unsigned(unsigned int val, int shift) noexcept {
        if (val == 0U) return 0U;
        const int shifted = static_cast<int>(val) + shift;
        return (shifted > 0) ? static_cast<unsigned int>(shifted) : 0U;
    }

    int shift_positive_int(int val, int shift) noexcept {
        if (val <= 0) return val;
        const int shifted = val + shift;
        return (shifted > 0) ? shifted : 0;
    }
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

// Использование идиомы Copy-and-Swap. Гарантирует строгую безопасность исключений.
Expression& Expression::operator=(Expression other) noexcept {
    components_.swap(other.components_);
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

bool Expression::has_type(ComponentType type) const noexcept {
    for (const auto& comp : components_) {
        if (comp->get_type() == type) return true;
    }
    return false;
}

Expression Expression::clone_without_operators() const {
    Expression result;
    for (const auto& comp : components_) {
        const Component* current = comp.get();

        while (current != nullptr && current->get_type() == ComponentType::Operator) {
            const auto* op = static_cast<const Operator*>(current);
            current = op->get_argument();
        }

        if (current == nullptr) {
            throw std::logic_error("Expression::clone_without_operators: Operator has null argument");
        }
        result.add_component(current->clone());
    }
    return result;
}


Expression Expression::extract_bare_fields() const {
    Expression result;

    for (const auto& comp : components_) {
        const Component* current = comp.get();

        while (current != nullptr && current->get_type() == ComponentType::Operator) {
            const auto* op = static_cast<const Operator*>(current);
            current = op->get_argument();
        }

        if (current != nullptr && current->get_type() == ComponentType::Field) {
            result.add_component(current->clone());
        }
    }

    return result;
}

std::vector<const Component*> Expression::get_components_of_type(ComponentType type) const {
    std::vector<const Component*> result;
    for (const auto& comp : components_) {
        if (comp->get_type() == type) {
            result.push_back(comp.get());
        }
    }
    return result;
}

void Expression::get_components_of_type(ComponentType type, std::vector<const Component*>& out_components) const {
    out_components.clear();
    // Резервируем память, чтобы избежать реаллокаций. В худшем случае элементов столько же, сколько в выражении.
    out_components.reserve(components_.size()); 
    for (const auto& comp : components_) {
        if (comp->get_type() == type) {
            out_components.push_back(comp.get());
        }
    }
}

bool Expression::is_structurally_equal(const Expression& other) const {
    if (components_.size() != other.components_.size()) return false;

    std::vector<const Component*> odd_this;
    std::vector<const Component*> even_this;
    odd_this.reserve(components_.size());
    even_this.reserve(components_.size());
    for (const auto& comp : components_) {
        if (comp->is_grassmann_odd()) {
            odd_this.push_back(comp.get());
        } else {
            even_this.push_back(comp.get());
        }
    }

    std::vector<const Component*> odd_other;
    std::vector<const Component*> even_other;
    odd_other.reserve(other.components_.size());
    even_other.reserve(other.components_.size());
    for (const auto& comp : other.components_) {
        if (comp->is_grassmann_odd()) {
            odd_other.push_back(comp.get());
        } else {
            even_other.push_back(comp.get());
        }
    }

    if (odd_this.size() != odd_other.size() || even_this.size() != even_other.size()) {
        return false;
    }

    // 1. Антикоммутирующие (грассманово-нечетные) компоненты обязаны совпадать строго по порядку
    for (size_t i = 0; i < odd_this.size(); ++i) {
        if (!odd_this[i]->is_structurally_equal(*odd_other[i])) {
            return false;
        }
    }

    // 2. Коммутирующие (грассманово-четные) компоненты сопоставляются как мультимножество
    std::vector<bool> matched(even_other.size(), false);
    for (const auto* comp1 : even_this) {
        bool found = false;
        for (size_t i = 0; i < even_other.size(); ++i) {
            if (!matched[i] && comp1->is_structurally_equal(*even_other[i])) {
                matched[i] = true;
                found = true;
                break;
            }
        }
        if (!found) return false;
    }
    return true;
}

bool Expression::is_topologically_equal(const Expression& other) const {
    // 1. Извлекаем только "голые" поля из обоих выражений
    // Это автоматически отбросит константы, генераторы, импульсы 
    // и "снимет" операторы D, оставив только суть (Field)
    Expression bare_this = this->extract_bare_fields();
    Expression bare_other = other.extract_bare_fields();

    const auto& fields1 = bare_this.get_components();
    const auto& fields2 = bare_other.get_components();

    // Если количество полей не совпадает, это точно разные вершины
    if (fields1.size() != fields2.size()) return false;
    
    // 2. Независимое от порядка сравнение (только для полей)
    std::vector<bool> matched(fields2.size(), false);
    for (const auto& f1 : fields1) {
        bool found = false;
        for (size_t i = 0; i < fields2.size(); ++i) {
            // Здесь вызовется Field::is_topologically_equal,
            // который сравнит только letter_ и conjugations_
            if (!matched[i] && f1->is_topologically_equal(*fields2[i])) {
                matched[i] = true;
                found = true;
                break;
            }
        }
        if (!found) return false;
    }
    return true;
}

void Expression::shift_indices(int point_shift, int gauge_shift, int spinor_shift) noexcept {
    for (auto& comp : components_) {
        comp->shift_indices(point_shift, gauge_shift, spinor_shift);
    }
}

int Expression::get_max_point() const noexcept {
    int max_pt = 0;
    for (const auto& comp : components_) {
        max_pt = std::max(max_pt, comp->get_max_point());
    }
    return max_pt;
}

int Expression::get_max_gauge_index() const noexcept {
    int max_idx = 0;
    for (const auto& comp : components_) {
        max_idx = std::max(max_idx, comp->get_max_gauge_index());
    }
    return max_idx;
}

int Expression::get_max_spinor_index() const noexcept {
    int max_sp = 0;
    for (const auto& comp : components_) {
        max_sp = std::max(max_sp, comp->get_max_spinor_index());
    }
    return max_sp;
}

std::vector<Field*> Expression::get_all_fields_mut() noexcept {
    std::vector<Field*> fields;
    for (auto& comp : components_) {
        Component* curr = comp.get();
        // Спускаемся внутрь операторов (итеративно, без рекурсии!)
        while (curr && curr->get_type() == ComponentType::Operator) {
            curr = static_cast<Operator*>(curr)->get_argument_mut();
        }
        // Если дошли до поля - берем его
        if (curr && curr->get_type() == ComponentType::Field) {
            fields.push_back(static_cast<Field*>(curr));
        }
    }
    return fields;
}

// ============================================================================
// 1. FIELD
// ============================================================================

Field::Field(std::string letter, int number, std::vector<char> conjugations, 
             int point, int gauge_index, int momentum_val, std::optional<int> qgraf_id,
             bool is_gauge_up)
    : letter_(std::move(letter)), 
      number_(number), 
      conjugations_(std::move(conjugations)),
      momentum_val_(momentum_val),
      qgraf_id_(qgraf_id) 
{
    if (number_ < 0) {
        throw std::invalid_argument("Field::Field: number cannot be negative");
    }
    if (point < 0 || gauge_index < 0) {
        throw std::invalid_argument("Field::Field: point and gauge_index cannot be negative");
    }
    point_ = static_cast<unsigned int>(point);
    gauge_index_ = static_cast<unsigned int>(gauge_index);
    is_gauge_up_ = (gauge_index_ == 0U) ? true : is_gauge_up;

    is_grassmann_odd_ = dict::ParticleTraits::is_grassmann_odd(letter_);
    is_source_ = dict::ParticleTraits::is_source(letter_);

    normalize_conjugations(conjugations_);
    momentum_factors_ = factorize_momentum(momentum_val_);
}

ComponentType Field::get_type() const noexcept { 
    return ComponentType::Field; 
}

std::unique_ptr<Component> Field::clone() const {
    return std::make_unique<Field>(*this);
}

bool Field::is_grassmann_odd() const noexcept {
    return is_grassmann_odd_;
}

const std::string& Field::get_letter() const noexcept { 
    return letter_; 
}

void Field::set_qgraf_id(int id) noexcept { 
    qgraf_id_ = id; 
}

std::optional<int> Field::get_qgraf_id() const noexcept { 
    return qgraf_id_; 
}

bool Field::has_conjugation(char type) const noexcept {
    return std::find(conjugations_.begin(), conjugations_.end(), type) != conjugations_.end();
}

const std::vector<char>& Field::get_conjugations() const noexcept {
    return conjugations_;
}

void Field::add_conjugation(char type) {
    conjugations_.push_back(type);
    normalize_conjugations(conjugations_);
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
    if (auto source_eq = dict::ParticleTraits::get_source_equivalent(letter_)) {
        letter_ = *source_eq; 
        is_source_ = true;
    }
}

bool Field::is_source() const noexcept { 
    return is_source_; 
}

// Новые геттеры импульса
int Field::get_momentum_value() const noexcept { 
    return momentum_val_; 
}

const std::vector<int>& Field::get_momentum_factors() const noexcept { 
    return momentum_factors_; 
}

bool Field::is_momentum_incoming() const noexcept { 
    return momentum_val_ < 0; 
}

bool Field::is_structurally_equal(const Component& other) const {
    if (other.get_type() != ComponentType::Field) return false;
    const auto& o = static_cast<const Field&>(other);
    
    // Сравниваем обновленные поля (включая положение калибровочного индекса ^ vs _)
    return letter_ == o.letter_ && 
           number_ == o.number_ &&
           conjugations_ == o.conjugations_ && 
           point_ == o.point_ &&
           gauge_index_ == o.gauge_index_ && 
           is_gauge_up_ == o.is_gauge_up_ &&
           momentum_val_ == o.momentum_val_ && 
           is_source_ == o.is_source_ && 
           qgraf_id_ == o.qgraf_id_ &&
           is_grassmann_odd_ == o.is_grassmann_odd_;
}

bool Field::is_topologically_equal(const Component& other) const {
    if (other.get_type() != ComponentType::Field) return false;
    const auto& o = static_cast<const Field&>(other);
    // Для топологии важны буква, номер поля и сопряжения. Индексы, точки и импульсы игнорируем!
    return letter_ == o.letter_ && number_ == o.number_ && conjugations_ == o.conjugations_;
}

void Field::shift_indices(int point_shift, int gauge_shift, int spinor_shift) noexcept {
    (void)spinor_shift;
    point_ = shift_positive_unsigned(point_, point_shift);
    gauge_index_ = shift_positive_unsigned(gauge_index_, gauge_shift);
}

int Field::get_max_point() const noexcept {
    return static_cast<int>(point_);
}

int Field::get_max_gauge_index() const noexcept {
    return static_cast<int>(gauge_index_);
}

void Field::set_momentum_value(int val) noexcept {
    momentum_val_ = val;
    // Просто переиспользуем уже написанную функцию!
    momentum_factors_ = factorize_momentum(momentum_val_); 
}


// ============================================================================
// 2. OPERATOR
// ============================================================================
Operator::Operator(std::string letter, std::vector<char> conjugations, int point,
                   std::optional<int> spinor_index_down, std::optional<int> spinor_index_up,
                   std::unique_ptr<Component> argument)
    : letter_(std::move(letter)), conjugations_(std::move(conjugations)),
      spinor_index_down_(spinor_index_down), spinor_index_up_(spinor_index_up),
      argument_(std::move(argument)) 
{
    // Защита от некорректных точек и отрицательных спинорных индексов
    if (point < 0) {
        throw std::invalid_argument("Operator::Operator: point cannot be negative");
    }
    if ((spinor_index_down_.has_value() && *spinor_index_down_ < 0) ||
        (spinor_index_up_.has_value() && *spinor_index_up_ < 0)) {
        throw std::invalid_argument("Operator::Operator: spinor index cannot be negative");
    }
    point_ = static_cast<unsigned int>(point);
    normalize_conjugations(conjugations_);
}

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
    return std::make_unique<Operator>(*this);
}

bool Operator::is_grassmann_odd() const noexcept {
    const bool arg_odd = argument_ ? argument_->is_grassmann_odd() : false;

    // Нечетное число свободных спинорных индексов (1: {_a} или {^a}) меняет четность;
    // четное число (0: D^2/D#^2 или 2: биспинор {_a^b}) сохраняет четность аргумента.
    const bool is_odd_operator = (spinor_index_down_.has_value() != spinor_index_up_.has_value());

    // XOR логика:
    return is_odd_operator != arg_odd;
}

const Component* Operator::get_argument() const noexcept { return argument_.get(); }
Component* Operator::get_argument_mut() noexcept { return argument_.get(); }

void Operator::set_argument(std::unique_ptr<Component> new_arg) noexcept {
    argument_ = std::move(new_arg);
}

std::unique_ptr<Component> Operator::extract_argument() noexcept {
    // std::move для unique_ptr передает владение наружу, обнуляя внутренний указатель
    return std::move(argument_);
}

bool Operator::has_conjugation(char type) const noexcept {
    return std::find(conjugations_.begin(), conjugations_.end(), type) != conjugations_.end();
}

const std::vector<char>& Operator::get_conjugations() const noexcept { return conjugations_; }

void Operator::add_conjugation(char type) {
    conjugations_.push_back(type);
    normalize_conjugations(conjugations_);
}

void Operator::remove_conjugation(char type) noexcept {
    auto it = std::find(conjugations_.begin(), conjugations_.end(), type);
    if (it != conjugations_.end()) conjugations_.erase(it);
}

void Operator::clear_conjugations() noexcept { conjugations_.clear(); }

bool Operator::is_structurally_equal(const Component& other) const {
    if (other.get_type() != ComponentType::Operator) return false;
    const auto& o = static_cast<const Operator&>(other);
    
    // Элегантное сравнение аргументов: если оба есть - сравниваем структурно.
    // Если обоих нет - они равны. Если есть только один - не равны.
    bool args_equal = (argument_ && o.argument_) 
                      ? argument_->is_structurally_equal(*o.argument_) 
                      : (!argument_ && !o.argument_);

    return letter_ == o.letter_ && 
           conjugations_ == o.conjugations_ &&
           point_ == o.point_ && 
           spinor_index_down_ == o.spinor_index_down_ &&
           spinor_index_up_ == o.spinor_index_up_ && 
           args_equal;
}

bool Operator::is_topologically_equal(const Component& other) const {
    if (other.get_type() != ComponentType::Operator) return false;
    const auto& o = static_cast<const Operator&>(other);
    
    bool args_equal = (argument_ && o.argument_) 
                      ? argument_->is_topologically_equal(*o.argument_) 
                      : (!argument_ && !o.argument_);

    // Опять же, спинорные индексы и точки игнорируем
    return letter_ == o.letter_ && conjugations_ == o.conjugations_ && args_equal;
}

void Operator::shift_indices(int point_shift, int gauge_shift, int spinor_shift) noexcept {
    point_ = shift_positive_unsigned(point_, point_shift);
    if (spinor_index_down_.has_value() && *spinor_index_down_ > 0) {
        *spinor_index_down_ = shift_positive_int(*spinor_index_down_, spinor_shift);
    }
    if (spinor_index_up_.has_value() && *spinor_index_up_ > 0) {
        *spinor_index_up_ = shift_positive_int(*spinor_index_up_, spinor_shift);
    }
    if (argument_) {
        argument_->shift_indices(point_shift, gauge_shift, spinor_shift);
    }
}

int Operator::get_max_point() const noexcept {
    const int arg_max = argument_ ? argument_->get_max_point() : 0;
    return std::max(static_cast<int>(point_), arg_max);
}

int Operator::get_max_gauge_index() const noexcept {
    return argument_ ? argument_->get_max_gauge_index() : 0;
}

int Operator::get_max_spinor_index() const noexcept {
    int max_sp = argument_ ? argument_->get_max_spinor_index() : 0;
    if (spinor_index_down_.has_value()) {
        max_sp = std::max(max_sp, *spinor_index_down_);
    }
    if (spinor_index_up_.has_value()) {
        max_sp = std::max(max_sp, *spinor_index_up_);
    }
    return max_sp;
}

// ============================================================================
// 3. CONSTANT
// ============================================================================
Constant::Constant(char letter, int power) : letter_(letter), power_(power) {}

ComponentType Constant::get_type() const noexcept { return ComponentType::Constant; }

std::unique_ptr<Component> Constant::clone() const {
    return std::make_unique<Constant>(*this);
}

bool Constant::is_grassmann_odd() const noexcept { return false; }

bool Constant::is_structurally_equal(const Component& other) const {
    if (other.get_type() != ComponentType::Constant) return false;
    const auto& o = static_cast<const Constant&>(other);
    return letter_ == o.letter_ && power_ == o.power_;
}

bool Constant::is_topologically_equal(const Component& other) const {
    if (other.get_type() != ComponentType::Constant) return false;
    const auto& o = static_cast<const Constant&>(other);
    return letter_ == o.letter_;
}
void Constant::shift_indices(int /*point_shift*/, int /*gauge_shift*/, int /*spinor_shift*/) noexcept { }

int Constant::get_max_gauge_index() const noexcept {
    return 0;
}

// ============================================================================
// 4. GENERATOR
// ============================================================================
Generator::Generator(char letter, std::vector<char> conjugations, std::vector<GeneratorIndex> indices)
    : letter_(letter), conjugations_(std::move(conjugations)), indices_(std::move(indices)) {
    normalize_conjugations(conjugations_);
}

bool Generator::has_conjugation(char type) const noexcept {
    return std::find(conjugations_.begin(), conjugations_.end(), type) != conjugations_.end();
}

void Generator::add_conjugation(char type) {
    conjugations_.push_back(type);
    normalize_conjugations(conjugations_);
}

void Generator::remove_conjugation(char type) noexcept {
    auto it = std::find(conjugations_.begin(), conjugations_.end(), type);
    if (it != conjugations_.end()) {
        conjugations_.erase(it);
    }
}

void Generator::clear_conjugations() noexcept {
    conjugations_.clear();
}

ComponentType Generator::get_type() const noexcept { return ComponentType::Generator; }

std::unique_ptr<Component> Generator::clone() const {
    return std::make_unique<Generator>(*this);
}

bool Generator::is_grassmann_odd() const noexcept { return false; }

bool Generator::is_structurally_equal(const Component& other) const {
    if (other.get_type() != ComponentType::Generator) return false;
    const auto& o = static_cast<const Generator&>(other);
    // Векторы можно сравнивать напрямую, так как мы определили operator== для GeneratorIndex
    return letter_ == o.letter_ && conjugations_ == o.conjugations_ && indices_ == o.indices_;
}

bool Generator::is_topologically_equal(const Component& other) const {
    if (other.get_type() != ComponentType::Generator) return false;
    const auto& o = static_cast<const Generator&>(other);
    // Индексы игнорируем!
    return letter_ == o.letter_ && conjugations_ == o.conjugations_;
}

void Generator::shift_indices(int point_shift, int gauge_shift, int spinor_shift) noexcept {
    (void)point_shift;
    (void)spinor_shift;
    for (auto& idx : indices_) {
        idx.value = shift_positive_int(idx.value, gauge_shift);
    }
}

int Generator::get_max_gauge_index() const noexcept {
    int max_idx = 0;
    for (const auto& idx : indices_) {
        max_idx = std::max(max_idx, idx.value);
    }
    return max_idx;
}

// ============================================================================
// 5. RESERVED CONSTANT
// ============================================================================
ReservedConstant::ReservedConstant(char letter, int number, int momentum_val, int power)
    : letter_(letter),
      momentum_val_(momentum_val),
      momentum_factors_(factorize_momentum(momentum_val)),
      power_(power)
{
    if (number < 0) {
        throw std::invalid_argument("ReservedConstant::ReservedConstant: number cannot be negative");
    }
    number_ = static_cast<unsigned int>(number);
}

ComponentType ReservedConstant::get_type() const noexcept { return ComponentType::ReservedConstant; }

std::unique_ptr<Component> ReservedConstant::clone() const {
    return std::make_unique<ReservedConstant>(*this);
}

bool ReservedConstant::is_grassmann_odd() const noexcept { return false; }

int ReservedConstant::get_momentum_value() const noexcept { return momentum_val_; }
const std::vector<int>& ReservedConstant::get_momentum_factors() const noexcept { return momentum_factors_; }

bool ReservedConstant::is_structurally_equal(const Component& other) const {
    if (other.get_type() != ComponentType::ReservedConstant) return false;
    const auto& o = static_cast<const ReservedConstant&>(other);
    return letter_ == o.letter_ &&
           number_ == o.number_ &&
           momentum_val_ == o.momentum_val_ &&
           power_ == o.power_;
}

bool ReservedConstant::is_topologically_equal(const Component& other) const {
    if (other.get_type() != ComponentType::ReservedConstant) return false;
    const auto& o = static_cast<const ReservedConstant&>(other);
    return letter_ == o.letter_;
}
void ReservedConstant::shift_indices(int /*point_shift*/, int /*gauge_shift*/, int /*spinor_shift*/) noexcept { }

int ReservedConstant::get_max_gauge_index() const noexcept {
    return 0;
}

// ============================================================================
// 6. MOMENTUM
// ============================================================================
Momentum::Momentum(char letter, int momentum_val, int power)
    : letter_(letter), momentum_val_(momentum_val), 
      momentum_factors_(factorize_momentum(momentum_val)), power_(power) {}

ComponentType Momentum::get_type() const noexcept { return ComponentType::Momentum; }

std::unique_ptr<Component> Momentum::clone() const {
    return std::make_unique<Momentum>(*this);
}

bool Momentum::is_grassmann_odd() const noexcept { return false; }

int Momentum::get_momentum_value() const noexcept { return momentum_val_; }
const std::vector<int>& Momentum::get_momentum_factors() const noexcept { return momentum_factors_; }
int Momentum::get_power() const noexcept { return power_; }

bool Momentum::is_structurally_equal(const Component& other) const {
    if (other.get_type() != ComponentType::Momentum) return false;
    const auto& o = static_cast<const Momentum&>(other);
    return letter_ == o.letter_ && momentum_val_ == o.momentum_val_ && power_ == o.power_;
}


bool Momentum::is_topologically_equal(const Component& other) const {
    if (other.get_type() != ComponentType::Momentum) return false;
    const auto& o = static_cast<const Momentum&>(other);
    return letter_ == o.letter_;
}
void Momentum::shift_indices(int /*point_shift*/, int /*gauge_shift*/, int /*spinor_shift*/) noexcept { }

int Momentum::get_max_gauge_index() const noexcept {
    return 0;
}

// ============================================================================
// 7. DELTA FUNCTION
// ============================================================================
DeltaFunction::DeltaFunction(char letter, int momentum_val, int point1, int point2)
    : letter_(letter), momentum_val_(momentum_val), momentum_factors_(factorize_momentum(momentum_val)) 
{
    if (point1 < 0 || point2 < 0) {
        throw std::invalid_argument("DeltaFunction::DeltaFunction: point indices cannot be negative");
    }
    point1_ = static_cast<unsigned int>(point1);
    point2_ = static_cast<unsigned int>(point2);
}

ComponentType DeltaFunction::get_type() const noexcept { return ComponentType::DeltaFunction; }

std::unique_ptr<Component> DeltaFunction::clone() const {
    return std::make_unique<DeltaFunction>(*this);
}

bool DeltaFunction::is_grassmann_odd() const noexcept { return false; }

int DeltaFunction::get_momentum_value() const noexcept { return momentum_val_; }
const std::vector<int>& DeltaFunction::get_momentum_factors() const noexcept { return momentum_factors_; }

bool DeltaFunction::is_structurally_equal(const Component& other) const {
    if (other.get_type() != ComponentType::DeltaFunction) return false;
    const auto& o = static_cast<const DeltaFunction&>(other);
    // В дельта-функции порядок точек не важен с точки зрения физики: d(x1-x2) = d(x2-x1),
    // но если нужна строгая синтаксическая проверка, оставляем жесткое сравнение:
    return letter_ == o.letter_ && momentum_val_ == o.momentum_val_ && 
           point1_ == o.point1_ && point2_ == o.point2_;
}

bool DeltaFunction::is_topologically_equal(const Component& other) const {
    if (other.get_type() != ComponentType::DeltaFunction) return false;
    const auto& o = static_cast<const DeltaFunction&>(other);
    // Точки и импульсы игнорируем
    return letter_ == o.letter_;
}

void DeltaFunction::shift_indices(int point_shift, int /*gauge_shift*/, int /*spinor_shift*/) noexcept {
    point1_ = shift_positive_unsigned(point1_, point_shift);
    point2_ = shift_positive_unsigned(point2_, point_shift);
}

int DeltaFunction::get_max_point() const noexcept {
    return static_cast<int>(std::max(point1_, point2_));
}

int DeltaFunction::get_max_gauge_index() const noexcept {
    return 0;
}

// ============================================================================
// 8. COMPLEX CONSTANT
// ============================================================================
ComplexConstant::ComplexConstant(std::vector<MathToken> numerator, 
                                 std::optional<std::vector<MathToken>> denominator)
    : numerator_(std::move(numerator)), denominator_(std::move(denominator)) {}

ComponentType ComplexConstant::get_type() const noexcept { return ComponentType::ComplexConstant; }

std::unique_ptr<Component> ComplexConstant::clone() const {
    return std::make_unique<ComplexConstant>(*this);
}

bool ComplexConstant::is_grassmann_odd() const noexcept { return false; }

const std::vector<MathToken>& ComplexConstant::get_numerator() const noexcept {
    return numerator_;
}

bool ComplexConstant::has_denominator() const noexcept {
    return denominator_.has_value();
}

const std::vector<MathToken>& ComplexConstant::get_denominator() const {
    return denominator_.value();
}

bool ComplexConstant::is_structurally_equal(const Component& other) const {
    if (other.get_type() != ComponentType::ComplexConstant) return false;
    const auto& o = static_cast<const ComplexConstant&>(other);
    
    // Сравниваем числители через нашу новую мощную функцию
    if (!are_tokens_equal(numerator_, o.numerator_)) return false;
    
    // Сравниваем знаменатели
    if (denominator_.has_value() != o.denominator_.has_value()) return false;
    if (denominator_.has_value()) {
        if (!are_tokens_equal(*denominator_, *o.denominator_)) return false;
    }
    
    return true;
}

bool ComplexConstant::is_topologically_equal(const Component& other) const {
    return is_structurally_equal(other);
}
void ComplexConstant::shift_indices(int point_shift, int gauge_shift, int spinor_shift) noexcept {
    for (auto& tok : numerator_) {
        if (tok.type == MathTokenType::Component && tok.component != nullptr) {
            tok.component->shift_indices(point_shift, gauge_shift, spinor_shift);
        }
    }
    if (denominator_.has_value()) {
        for (auto& tok : *denominator_) {
            if (tok.type == MathTokenType::Component && tok.component != nullptr) {
                tok.component->shift_indices(point_shift, gauge_shift, spinor_shift);
            }
        }
    }
}

int ComplexConstant::get_max_point() const noexcept {
    int max_pt = 0;
    for (const auto& tok : numerator_) {
        if (tok.type == MathTokenType::Component && tok.component != nullptr) {
            max_pt = std::max(max_pt, tok.component->get_max_point());
        }
    }
    if (denominator_.has_value()) {
        for (const auto& tok : *denominator_) {
            if (tok.type == MathTokenType::Component && tok.component != nullptr) {
                max_pt = std::max(max_pt, tok.component->get_max_point());
            }
        }
    }
    return max_pt;
}

int ComplexConstant::get_max_gauge_index() const noexcept {
    int max_idx = 0;
    for (const auto& tok : numerator_) {
        if (tok.type == MathTokenType::Component && tok.component != nullptr) {
            max_idx = std::max(max_idx, tok.component->get_max_gauge_index());
        }
    }
    if (denominator_.has_value()) {
        for (const auto& tok : *denominator_) {
            if (tok.type == MathTokenType::Component && tok.component != nullptr) {
                max_idx = std::max(max_idx, tok.component->get_max_gauge_index());
            }
        }
    }
    return max_idx;
}

int ComplexConstant::get_max_spinor_index() const noexcept {
    int max_sp = 0;
    for (const auto& tok : numerator_) {
        if (tok.type == MathTokenType::Component && tok.component != nullptr) {
            max_sp = std::max(max_sp, tok.component->get_max_spinor_index());
        }
    }
    if (denominator_.has_value()) {
        for (const auto& tok : *denominator_) {
            if (tok.type == MathTokenType::Component && tok.component != nullptr) {
                max_sp = std::max(max_sp, tok.component->get_max_spinor_index());
            }
        }
    }
    return max_sp;
}

// ============================================================================
// 9. NUMERIC CONSTANT
// ============================================================================
NumericConstant::NumericConstant(std::int64_t numerator, std::int64_t denominator) 
    : numerator_(numerator), denominator_(denominator) {
    if (denominator_ == 0) {
        throw std::invalid_argument("NumericConstant: denominator cannot be zero");
    }

    if (denominator_ < 0) {
        numerator_ = -numerator_;
        denominator_ = -denominator_;
    }

    const std::int64_t g = std::gcd(numerator_, denominator_);
    if (g > 0) {
        numerator_ /= g;
        denominator_ /= g;
    }
}

ComponentType NumericConstant::get_type() const noexcept { return ComponentType::NumericConstant; }

std::unique_ptr<Component> NumericConstant::clone() const {
    return std::make_unique<NumericConstant>(*this);
}

bool NumericConstant::is_grassmann_odd() const noexcept { return false; }

std::int64_t NumericConstant::get_numerator() const noexcept { return numerator_; }
std::int64_t NumericConstant::get_denominator() const noexcept { return denominator_; }

void NumericConstant::multiply_by(const NumericConstant& other) noexcept {
    if (numerator_ == 0 || other.numerator_ == 0) {
        numerator_ = 0;
        denominator_ = 1;
        return;
    }

    // Предварительное крест-накрест сокращение на НОД до умножения исключает переполнение int64_t
    const std::int64_t g1 = std::gcd(numerator_, other.denominator_);
    const std::int64_t g2 = std::gcd(other.numerator_, denominator_);

    numerator_ = (numerator_ / g1) * (other.numerator_ / g2);
    denominator_ = (denominator_ / g2) * (other.denominator_ / g1);

    if (denominator_ < 0) {
        numerator_ = -numerator_;
        denominator_ = -denominator_;
    }
}

bool NumericConstant::is_topologically_equal(const Component& other) const {
    // Топология констант не отличается от их структуры
    return is_structurally_equal(other); 
}
void NumericConstant::shift_indices(int /*point_shift*/, int /*gauge_shift*/, int /*spinor_shift*/) noexcept { }
int NumericConstant::get_max_gauge_index() const noexcept {
    return 0;
}

void NumericConstant::multiply_by(std::int64_t multiplier) noexcept {
    if (numerator_ == 0 || multiplier == 0) {
        numerator_ = 0;
        denominator_ = 1;
        return;
    }
    const std::int64_t g = std::gcd(multiplier, denominator_);
    numerator_ *= (multiplier / g);
    denominator_ /= g;
}

void NumericConstant::add(const NumericConstant& other) noexcept {
    if (other.numerator_ == 0) {
        return;
    }
    if (numerator_ == 0) {
        numerator_ = other.numerator_;
        denominator_ = other.denominator_;
        return;
    }

    const std::int64_t g = std::gcd(denominator_, other.denominator_);
    const std::int64_t left_scale = other.denominator_ / g;
    const std::int64_t right_scale = denominator_ / g;

    numerator_ = numerator_ * left_scale + other.numerator_ * right_scale;
    denominator_ = denominator_ * left_scale;

    if (numerator_ == 0) {
        denominator_ = 1;
        return;
    }

    const std::int64_t g_norm = std::gcd(numerator_, denominator_);
    numerator_ /= g_norm;
    denominator_ /= g_norm;

    if (denominator_ < 0) {
        numerator_ = -numerator_;
        denominator_ = -denominator_;
    }
}

NumericConstant NumericConstant::abs() const noexcept {
    NumericConstant copy = *this;
    if (copy.numerator_ < 0) {
        copy.numerator_ = -copy.numerator_;
    }
    return copy;
}

bool NumericConstant::is_structurally_equal(const Component& other) const {
    if (other.get_type() != ComponentType::NumericConstant) return false;
    const auto& o = static_cast<const NumericConstant&>(other);
    return numerator_ == o.numerator_ && denominator_ == o.denominator_;
}

} // namespace dg::core