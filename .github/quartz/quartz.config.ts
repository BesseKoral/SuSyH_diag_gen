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
 * 2. Извлекает чистое человекочитаемое название статьи из первого заголовка `# H1`
 *    в frontmatter.title (для проводника, графа связей, поиска и обратных ссылок)
 *    и убирает дублирующий первый H1 из тела статьи (его рендерит ArticleTitle).
 */
const DocsAdapter: QuartzTransformerPlugin = () => ({
  name: "SuSyHDocsAdapter",
  textTransform(_ctx, src) {
    return src.replace(/\]\(README\.md(#[^)]*)?\)/g, "](index.md$1)")
  },
  markdownPlugins(ctx) {
    return [
      () => {
        return (tree: Root, file) => {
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

          const firstNode = tree.children[0]
          if (firstNode && firstNode.type === "heading" && firstNode.depth === 1) {
            const extractedTitle = toString(firstNode).trim()
            if (extractedTitle.length > 0 && file.data.frontmatter) {
              file.data.frontmatter.title = extractedTitle
            }
            tree.children.shift()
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
