import { QuartzConfig } from "./quartz/cfg"
import * as Plugin from "./quartz/plugins"
import { QuartzTransformerPlugin } from "./quartz/plugins/types"
import { FullSlug } from "./quartz/util/path"
import { Root } from "mdast"
import { toString } from "mdast-util-to-string"

/**
 * Адаптер документации SuSyH DiagramGenerator (docs/) для Quartz 4:
 * 1. Отображает стартовый docs/README.md (GitHub landing page) в корневую страницу сайта index (/),
 *    сохраняя редирект /README -> / и реальную git-историю коммитов из папки docs/.
 * 2. Поддерживает двухстрочные GFM-совместимые callout-блоки (`> [!TIP]\n> **Заголовок**`),
 *    сливая заголовок обратно в шапку callout для чистого рендеринга в Quartz 4.
 * 3. Извлекает чистое человекочитаемое название статьи из первого заголовка `# H1`
 *    в frontmatter.title (корректно пропуская возможный узел YAML frontmatter)
 *    и убирает дублирующий первый H1 из тела статьи (его рендерит ArticleTitle).
 */
const DocsAdapter: QuartzTransformerPlugin = () => ({
  name: "SuSyHDocsAdapter",
  textTransform(_ctx, src) {
    const lines = src.split("\n")
    const out: string[] = []
    let inFence = false
    let fenceChar = ""
    for (let i = 0; i < lines.length; i++) {
      const line = lines[i]
      const trimmed = line.trimStart()
      const fenceMatch = trimmed.match(/^(`{3,}|~{3,})/)
      if (fenceMatch) {
        const ch = fenceMatch[1][0]
        if (!inFence) {
          inFence = true
          fenceChar = ch
        } else if (ch === fenceChar && trimmed.slice(fenceMatch[1].length).trim() === "") {
          inFence = false
          fenceChar = ""
        }
        out.push(line)
        continue
      }
      if (!inFence) {
        const calloutHead = line.match(
          /^(\s*>\s*\[!(?:NOTE|TIP|IMPORTANT|WARNING|CAUTION)\][+-]?)[ \t]*\r?$/,
        )
        if (calloutHead && i + 1 < lines.length) {
          const nextTitle = lines[i + 1].match(/^\s*>\s*\*\*(.+?)\*\*[ \t]*\r?$/)
          if (nextTitle && !nextTitle[1].includes("**")) {
            out.push(`${calloutHead[1]} ${nextTitle[1]}`)
            i += 1
            if (i + 1 < lines.length && /^\s*>[ \t]*\r?$/.test(lines[i + 1])) {
              i += 1
            }
            continue
          }
        }
      }
      out.push(line)
    }
    return out.join("\n")
  },
  markdownPlugins(ctx) {
    return [
      () => {
        return (tree: Root, file) => {
          const rawStem = file.stem ?? ""
          if (file.data.slug === ("README" as FullSlug)) {
            file.data.slug = "index" as FullSlug
            const idx = ctx.allSlugs.indexOf("README" as FullSlug)
            if (idx !== -1) {
              ctx.allSlugs[idx] = "index" as FullSlug
            } else if (!ctx.allSlugs.includes("index" as FullSlug)) {
              ctx.allSlugs.push("index" as FullSlug)
            }
            const aliases = file.data.aliases ?? []
            if (!aliases.includes("README" as FullSlug)) {
              aliases.push("README" as FullSlug)
            }
            file.data.aliases = aliases
          }

          // Переписываем ссылки на корневой README.md -> index.md только в AST-узлах link (не затрагивая блоки кода)
          if (!file.data.slug?.includes("/")) {
            const rewriteLinks = (node: unknown) => {
              if (!node || typeof node !== "object") return
              const rec = node as { type?: string; url?: string; children?: unknown[] }
              if (rec.type === "link" && typeof rec.url === "string") {
                const m = rec.url.match(/^(?:\.\/)?README(?:\.md)?(#.*)?$/)
                if (m) {
                  rec.url = `index.md${m[1] ?? ""}`
                }
              }
              if (Array.isArray(rec.children)) {
                for (const child of rec.children) rewriteLinks(child)
              }
            }
            rewriteLinks(tree)
          }

          const h1Idx = tree.children.findIndex((n) => n.type !== "yaml" && n.type !== "toml")
          const firstNode = h1Idx !== -1 ? tree.children[h1Idx] : undefined
          if (firstNode && firstNode.type === "heading" && firstNode.depth === 1) {
            const extractedTitle = toString(firstNode).trim()
            if (extractedTitle.length > 0 && file.data.frontmatter) {
              const curTitle = file.data.frontmatter.title
              if (!curTitle || curTitle === rawStem || curTitle === "README") {
                file.data.frontmatter.title = extractedTitle
              }
            }
            tree.children.splice(h1Idx, 1)
          }
        }
      },
    ]
  },
})

const config: QuartzConfig = {
  configuration: {
    pageTitle: "SuSyH dg · Wiki",
    pageTitleSuffix: " — SuSyH DiagramGenerator",
    enableSPA: true,
    enablePopovers: true,
    analytics: null,
    locale: "ru-RU",
    baseUrl: "bessekoral.github.io/SuSyH_diag_gen",
    ignorePatterns: ["private", "templates", ".obsidian"],
    defaultDateType: "modified",
    theme: {
      fontOrigin: "googleFonts",
      cdnCaching: true,
      typography: {
        header: "Inter",
        body: "IBM Plex Sans",
        code: "IBM Plex Mono",
      },
      colors: {
        lightMode: {
          light: "#faf8f8",
          lightgray: "#e5e5e5",
          gray: "#b8b8b8",
          darkgray: "#3a3a3c",
          dark: "#1d1d1f",
          secondary: "#284b63",
          tertiary: "#52796f",
          highlight: "rgba(40, 75, 99, 0.12)",
          textHighlight: "#fff23688",
        },
        darkMode: {
          light: "#161618",
          lightgray: "#393639",
          gray: "#646464",
          darkgray: "#d4d4d4",
          dark: "#ebebec",
          secondary: "#7b97aa",
          tertiary: "#84a59d",
          highlight: "rgba(143, 159, 169, 0.15)",
          textHighlight: "#b3aa0288",
        },
      },
    },
  },
  plugins: {
    transformers: [
      Plugin.FrontMatter(),
      DocsAdapter(),
      Plugin.CreatedModifiedDate({
        priority: ["frontmatter", "git", "filesystem"],
      }),
      Plugin.SyntaxHighlighting({
        theme: {
          light: "github-light",
          dark: "github-dark",
        },
        keepBackground: false,
      }),
      Plugin.ObsidianFlavoredMarkdown({
        enableInHtmlEmbed: false,
        parseTags: false,
        parseArrows: false,
        highlight: false,
      }),
      Plugin.GitHubFlavoredMarkdown(),
      Plugin.TableOfContents({ maxDepth: 3 }),
      Plugin.CrawlLinks({
        markdownLinkResolution: "shortest",
        prettyLinks: false,
      }),
      Plugin.Description(),
      Plugin.Latex({ renderEngine: "katex" }),
    ],
    filters: [Plugin.RemoveDrafts()],
    emitters: [
      Plugin.AliasRedirects(),
      Plugin.ComponentResources(),
      Plugin.ContentPage(),
      Plugin.FolderPage(),
      Plugin.TagPage(),
      Plugin.ContentIndex({
        enableSiteMap: true,
        enableRSS: true,
      }),
      Plugin.Assets(),
      Plugin.Static(),
      Plugin.Favicon(),
      Plugin.NotFoundPage(),
    ],
  },
}

export default config
