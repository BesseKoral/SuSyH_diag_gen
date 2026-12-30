#!/usr/bin/env bash
# ==============================================================================
# Локальный пользовательский скрипт сборки и установки внешнего генератора QGRAF
# для библиотеки DiagramGenerator.
#
# ВАЖНО: QGRAF (Copyright 1990-2026 by Paulo Nogueira) НЕ входит в состав
# репозитория DiagramGenerator и устанавливается пользователем самостоятельно
# исключительно для академических исследований и преподавания.
# ==============================================================================

set -euo pipefail

PREFIX="${HOME}/.local/bin"
COMPILER="${FC:-gfortran}"
ACCEPT_LICENSE=0
FROM_SOURCE=""

print_usage() {
    cat <<'EOF'
Использование:
  ./scripts/setup_qgraf.sh [ОПЦИИ]

Назначение:
  Локально компилирует и устанавливает актуальную стабильную ветку QGRAF (3.x)
  в пользовательскую директорию для работы с библиотекой DiagramGenerator.

Опции:
  --prefix <DIR>              Директория установки бинарника 'qgraf'
                              (по умолчанию: ~/.local/bin)
  --from-source <PATH>        Собрать QGRAF офлайн из уже скачанного пользователем
                              локального файла (.f08, .f, .tgz или .tar.gz)
  --compiler <FC>             Компилятор Fortran 2008+ (по умолчанию: $FC или gfortran)
  --accept-qgraf-license      Подтвердить академическое назначение и согласие
                              с условиями лицензии Паулу Ногейры (QGRAF)
  -h, --help                  Показать эту справку и выйти

Примеры:
  ./scripts/setup_qgraf.sh
  ./scripts/setup_qgraf.sh --from-source ~/Downloads/qgraf-3.6.10.tgz --prefix ~/.local/bin
EOF
}

while [[ $# -gt 0 ]]; do
    case "$1" in
        -h|--help)
            print_usage
            exit 0
            ;;
        --accept-qgraf-license)
            ACCEPT_LICENSE=1
            shift
            ;;
        --prefix)
            if [[ $# -lt 2 ]]; then
                echo "[ОШИБКА] Опция --prefix требует указания пути директории." >&2
                exit 2
            fi
            PREFIX="$2"
            shift 2
            ;;
        --from-source)
            if [[ $# -lt 2 ]]; then
                echo "[ОШИБКА] Опция --from-source требует пути к файлу .f08/.f/.tgz." >&2
                exit 2
            fi
            FROM_SOURCE="$2"
            shift 2
            ;;
        --compiler)
            if [[ $# -lt 2 ]]; then
                echo "[ОШИБКА] Опция --compiler требует имени или пути компилятора." >&2
                exit 2
            fi
            COMPILER="$2"
            shift 2
            ;;
        *)
            echo "[ОШИБКА] Неизвестная опция: $1 (см. --help)" >&2
            exit 2
            ;;
    esac
done

# 1. Ранняя проверка наличия компилятора Fortran ДО любых сетевых запросов
if ! command -v "$COMPILER" >/dev/null 2>&1; then
    cat >&2 <<EOF
[ОШИБКА] Компилятор Fortran '$COMPILER' не найден в системе.
Для сборки QGRAF из исходного кода требуется GNU Fortran (gfortran >= 10).

Установите пакет компилятора для вашего дистрибутива:
  Arch / Manjaro : sudo pacman -S gcc-fortran
  Ubuntu / Debian: sudo apt install gfortran
  Fedora / RHEL  : sudo dnf install gcc-gfortran
  openSUSE       : sudo zypper install gcc-fortran
EOF
    exit 1
fi

if [[ -n "$FROM_SOURCE" && ! -f "$FROM_SOURCE" ]]; then
    echo "[ОШИБКА] Исходный файл не найден: $FROM_SOURCE" >&2
    exit 1
fi

# 2. Уведомление и явное подтверждение академической лицензии QGRAF
cat <<'EOF'
================================================================================
УВЕДОМЛЕНИЕ О ЛИЦЕНЗИИ QGRAF (Copyright 1990-2026 by Paulo Nogueira)
Официальная страница: http://cefema-gt.tecnico.ulisboa.pt/~paulo/qgraf.html

1. QGRAF является бесплатным авторским ПО (gratis, НЕ Open Source).
2. Использование разрешено СТРОГО для фундаментальных академических научных
   исследований и преподавания/обучения (Academic Research and Teaching only).
   Любое коммерческое использование запрещено.
3. Редистрибуция исходного кода или скомпилированных бинарников QGRAF без
   явного разрешения автора запрещена.
4. При публикации научных результатов обязательно цитирование статьи:
   P. Nogueira, J. Comput. Phys. 105 (1993) 279-289.
================================================================================
EOF

if [[ "$ACCEPT_LICENSE" -ne 1 ]]; then
    if [[ ! -t 0 ]]; then
        echo "[ОШИБКА] Неинтерактивный запуск без подтверждения лицензии." >&2
        echo "Ознакомьтесь с условиями выше и передайте флаг --accept-qgraf-license." >&2
        exit 1
    fi
    read -r -p "Подтверждаете академическое использование и принимаете условия лицензии QGRAF? [y/N]: " REPLY
    case "$REPLY" in
        [yY]|[yY][eE][sS])
            ;;
        *)
            echo "Установка отменена пользователем." >&2
            exit 1
            ;;
    esac
fi

WORK_DIR="$(mktemp -d "${TMPDIR:-/tmp}/dg_setup_qgraf.XXXXXX")"
trap 'rm -rf "$WORK_DIR"' EXIT

# 3. Получение исходного кода QGRAF (офлайн или stable-архив ветки 3.x)
if [[ -n "$FROM_SOURCE" ]]; then
    case "$FROM_SOURCE" in
        *.tgz|*.tar.gz)
            tar -xzf "$FROM_SOURCE" -C "$WORK_DIR"
            ;;
        *.f08|*.f|*.f90|*.F08|*.F90)
            cp "$FROM_SOURCE" "$WORK_DIR/"
            ;;
        *)
            echo "[ОШИБКА] Неподдерживаемое расширение исходника: $FROM_SOURCE" >&2
            exit 1
            ;;
    esac
else
    QGRAF_HOST="http://qgraf.tecnico.ulisboa.pt"
    QGRAF_ARCHIVE_URL="${QGRAF_HOST}/links/qgraf-3.s.tgz"
    ARCHIVE_PATH="${WORK_DIR}/qgraf.tgz"
    echo ">>> Загрузка актуального stable-релиза QGRAF 3.x с официального сервера..."
    if command -v wget >/dev/null 2>&1; then
        wget --quiet --user=anonymous --password=anonymous -O "$ARCHIVE_PATH" "$QGRAF_ARCHIVE_URL"
    elif command -v curl >/dev/null 2>&1; then
        curl -fsSL -u anonymous:anonymous -o "$ARCHIVE_PATH" "$QGRAF_ARCHIVE_URL"
    else
        echo "[ОШИБКА] Для автоматической загрузки нужен wget или curl (либо используйте --from-source)." >&2
        exit 1
    fi
    tar -xzf "$ARCHIVE_PATH" -C "$WORK_DIR"
fi

SRC_FILE="$(find "$WORK_DIR" -maxdepth 2 -type f \( -name 'qgraf*.f08' -o -name 'qgraf*.f' \) | sort | tail -n 1)"
if [[ -z "$SRC_FILE" ]]; then
    echo "[ОШИБКА] В рабочей директории не найден исходный файл qgraf*.f08 / qgraf*.f." >&2
    exit 1
fi

# 4. Безопасная компиляция в чистой папке модулей (-Os, -cpp, -J fmodules, БЕЗ -Ofast!)
echo ">>> Компиляция $(basename "$SRC_FILE") через '$COMPILER'..."
mkdir -p "${WORK_DIR}/fmodules"
"$COMPILER" -cpp -Os -J "${WORK_DIR}/fmodules" "$SRC_FILE" -o "${WORK_DIR}/qgraf"

# 5. Верификация собранного бинарника и отсев дефектных релизов
mkdir -p "${WORK_DIR}/verify_empty"
VER_OUT="$(cd "${WORK_DIR}/verify_empty" && "${WORK_DIR}/qgraf" --version 2>&1 || true)"
if [[ "$VER_OUT" =~ [Qq][Gg][Rr][Aa][Ff]-3\.6\.[0-3]([^0-9]|$) ]] || \
   [[ "$VER_OUT" =~ [Qq][Gg][Rr][Aa][Ff]-4\.0\.[0-4]([^0-9]|$) ]]; then
    echo "[ОШИБКА] Собранный релиз QGRAF ($VER_OUT) содержит известные критические ошибки." >&2
    echo "Используйте актуальный стабильный релиз (>= 3.6.4 или >= 4.0.5)." >&2
    exit 1
fi

# 6. Установка бинарника в целевой префикс
mkdir -p "$PREFIX"
DEST_BIN="${PREFIX%/}/qgraf"
install -m 0755 "${WORK_DIR}/qgraf" "$DEST_BIN"

echo ">>> QGRAF успешно установлен: ${DEST_BIN}"
if [[ -n "$VER_OUT" ]]; then
    echo ">>> Версия: ${VER_OUT}"
fi
cat <<EOF

Чтобы DiagramGenerator автоматически находил установленный QGRAF,
добавьте '${PREFIX%/}' в системный PATH или задайте переменную окружения:
  export DG_QGRAF_EXECUTABLE="${DEST_BIN}"
EOF
