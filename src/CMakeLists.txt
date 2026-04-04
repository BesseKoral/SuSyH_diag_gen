# Перечисление всех файлов с исходным кодом
# Удален config/rules_loader.cpp
set(DG_SOURCES
    api/generator.cpp
    core/entities.cpp
    io/theory_parser.cpp
    io/qgraf_parser.cpp
    adapter/qgraf_runner.cpp
    processor/manipulator.cpp
)

# Библиотека с именем dg_core, STATIC т.к. она будет вшита прямо в конечную программу
add_library(dg_core STATIC ${DG_SOURCES})

# Включаем режим максимальной строгости для нашей библиотеки (PRIVATE)
target_compile_options(dg_core PRIVATE
    -Wall                   # Базовые предупреждения
    -Wextra                 # Дополнительные предупреждения
    -Wpedantic              # Требовать строгого соответствия стандарту ISO C++
    -Werror                 # ПРЕВРАТИТЬ ВСЕ ПРЕДУПРЕЖДЕНИЯ В ОШИБКИ (программа не соберется, если есть хоть один ворнинг)
    -Wshadow                # Предупреждать, если локальная переменная перекрывает глобальную
    -Wconversion            # Предупреждать о неявных преобразованиях типов (например, double в int)
    -Wsign-conversion       # Предупреждать при преобразовании между signed и unsigned
    -Wcast-align            # Предупреждать о плохом приведении указателей
    -Wunused                # Предупреждать о неиспользуемых переменных
    -Wnull-dereference      # Предупреждать о возможном разыменовании нулевого указателя
    -Wformat=2              # Строгая проверка функций форматирования
)

# 1. PUBLIC: Эти файлы (в папке include) будут доступны и нашей библиотеке, 
# и любой внешней программе, которая захочет нашу библиотеку использовать.
target_include_directories(dg_core PUBLIC ${CMAKE_SOURCE_DIR}/include)  

# 2. PRIVATE: Эта папка (src и все подпапки) доступна только внутри библиотеки. 
# Это позволяет нам писать внутри кода просто #include "core/entities.h", а не вычислять длинные пути.
target_include_directories(dg_core PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})