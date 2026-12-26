<?php
declare(strict_types=1);

namespace Triad\Cli;

use RuntimeException;

/**
 * Minimal build-time compiler for Triad single-file PHP views (app/pages/*.php).
 *
 * Compiles #[Action('name')] / #[State('name')] functions + declarative HTML template
 * into:
 *   - public/index.html         (static 0ms first-paint shell)
 *   - public/triad.compiled.js  (safe DOM patcher using createElement + textContent only)
 *   - routes.lock.json          (locked route allowlist + typed parameter schema)
 *   - main.php                  (generated WebView bootstrap binding handlers)
 */
final class Compiler
{
    /** @return array{page: string, actions: int, states: int, outputs: list<string>} */
    public function compileApp(string $appDir): array
    {
        $appDir = rtrim($appDir, '/\\');
        $pagesDir = $appDir . DIRECTORY_SEPARATOR . 'pages';
        if (!is_dir($pagesDir)) {
            throw new RuntimeException("Pages directory not found: {$pagesDir}");
        }

        $pages = glob($pagesDir . DIRECTORY_SEPARATOR . '*.php') ?: [];
        if ($pages === []) {
            throw new RuntimeException("No .php pages found in {$pagesDir}");
        }

        // v1 vertical slice compiles the first page (e.g., notes.php).
        $pagePath = $pages[0];
        $source = file_get_contents($pagePath);
        if ($source === false) {
            throw new RuntimeException("Failed to read page: {$pagePath}");
        }

        [$phpCode, $htmlTemplate] = $this->splitPage($source);
        $meta = $this->parseAttributes($phpCode);
        [$staticHtml, $bindings] = $this->compileTemplate($htmlTemplate, $meta['states']);

        $publicDir = $appDir . DIRECTORY_SEPARATOR . 'public';
        if (!is_dir($publicDir) && !mkdir($publicDir, 0775, true) && !is_dir($publicDir)) {
            throw new RuntimeException("Failed to create public dir: {$publicDir}");
        }

        $title = $this->extractTitle($staticHtml) ?? 'Triad App';
        $fullHtml = $this->wrapHtmlDocument($title, $staticHtml);
        $compiledJs = $this->emitCompiledJs($meta['actions'], $meta['states'], $bindings);
        $routesLock = $this->emitRoutesLock($meta['actions'], $meta['states']);
        $mainPhp = $this->emitMainPhp($pagePath, $appDir, $title, $meta['actions'], $meta['states']);

        $htmlOut = $publicDir . DIRECTORY_SEPARATOR . 'index.html';
        $jsOut = $publicDir . DIRECTORY_SEPARATOR . 'triad.compiled.js';
        $routesOut = $appDir . DIRECTORY_SEPARATOR . 'routes.lock.json';
        $mainOut = $appDir . DIRECTORY_SEPARATOR . 'main.php';

        file_put_contents($htmlOut, $fullHtml);
        file_put_contents($jsOut, $compiledJs);
        file_put_contents($routesOut, json_encode($routesLock, JSON_PRETTY_PRINT | JSON_UNESCAPED_SLASHES) . "\n");
        file_put_contents($mainOut, $mainPhp);

        return [
            'page' => $pagePath,
            'actions' => count($meta['actions']),
            'states' => count($meta['states']),
            'outputs' => [$htmlOut, $jsOut, $routesOut, $mainOut],
        ];
    }

    /** @return array{0: string, 1: string} */
    private function splitPage(string $source): array
    {
        $tokens = token_get_all($source);
        $depth = 0;
        $offset = 0;
        $splitAt = null;
        $inPhp = false;

        foreach ($tokens as $tok) {
            $text = is_array($tok) ? $tok[1] : $tok;
            $id = is_array($tok) ? $tok[0] : null;

            if ($id === T_OPEN_TAG) {
                $inPhp = true;
            } elseif ($inPhp && ($text === '{' || $id === T_CURLY_OPEN || $id === T_DOLLAR_OPEN_CURLY_BRACES)) {
                $depth++;
            } elseif ($inPhp && $text === '}') {
                $depth--;
            } elseif ($id === T_CLOSE_TAG && $depth === 0) {
                $splitAt = $offset + strlen($text);
                break;
            }
            $offset += strlen($text);
        }

        if ($splitAt === null) {
            return [$source, ''];
        }

        return [substr($source, 0, $splitAt), ltrim(substr($source, $splitAt))];
    }

    /**
     * Parses #[Action('name')] and #[State('name')] attributes on top-level functions.
     *
     * @return array{
     *   actions: list<array{name: string, fn: string, params: list<array{name: string, type: string}>}>,
     *   states: list<array{name: string, fn: string, params: list<array{name: string, type: string}>}>
     * }
     */
    private function parseAttributes(string $phpCode): array
    {
        $tokens = token_get_all($phpCode);
        $count = count($tokens);
        $actions = [];
        $states = [];
        $pending = [];

        for ($i = 0; $i < $count; $i++) {
            $tok = $tokens[$i];
            if (is_array($tok) && $tok[0] === T_ATTRIBUTE) {
                $attrBuf = '';
                $bracketDepth = 1;
                $i++;
                while ($i < $count && $bracketDepth > 0) {
                    $t = $tokens[$i];
                    $txt = is_array($t) ? $t[1] : $t;
                    if ($txt === '[') {
                        $bracketDepth++;
                    } elseif ($txt === ']') {
                        $bracketDepth--;
                        if ($bracketDepth === 0) {
                            break;
                        }
                    }
                    $attrBuf .= $txt;
                    $i++;
                }
                if (preg_match('/^\s*(Action|State)\s*\(\s*[\'"]([a-zA-Z0-9_]+)[\'"]\s*\)\s*$/', $attrBuf, $m)) {
                    $pending[] = ['kind' => $m[1], 'name' => $m[2]];
                }
                continue;
            }

            if ($pending !== [] && is_array($tok) && $tok[0] === T_FUNCTION) {
                $fnName = null;
                $j = $i + 1;
                while ($j < $count) {
                    $t = $tokens[$j];
                    if (is_array($t) && $t[0] === T_STRING) {
                        $fnName = $t[1];
                        break;
                    }
                    $j++;
                }

                // Collect parameter list between '(' and ')'
                $params = [];
                while ($j < $count && (is_array($tokens[$j]) ? $tokens[$j][1] : $tokens[$j]) !== '(') {
                    $j++;
                }
                if ($j < $count) {
                    $j++;
                    $paramBuf = '';
                    $parenDepth = 1;
                    while ($j < $count && $parenDepth > 0) {
                        $txt = is_array($tokens[$j]) ? $tokens[$j][1] : $tokens[$j];
                        if ($txt === '(') {
                            $parenDepth++;
                        } elseif ($txt === ')') {
                            $parenDepth--;
                            if ($parenDepth === 0) {
                                break;
                            }
                        }
                        $paramBuf .= $txt;
                        $j++;
                    }
                    foreach (array_filter(array_map('trim', explode(',', $paramBuf))) as $part) {
                        if (preg_match('/^(?:(\??[a-zA-Z_\\\\][a-zA-Z0-9_\\\\|]*)\s+)?\$([a-zA-Z_][a-zA-Z0-9_]*)/', $part, $pm)) {
                            $params[] = [
                                'name' => $pm[2],
                                'type' => $pm[1] !== '' ? $pm[1] : 'mixed',
                            ];
                        }
                    }
                }

                if ($fnName !== null) {
                    foreach ($pending as $attr) {
                        $entry = ['name' => $attr['name'], 'fn' => $fnName, 'params' => $params];
                        if ($attr['kind'] === 'Action') {
                            $actions[] = $entry;
                        } else {
                            $states[] = $entry;
                        }
                    }
                }
                $pending = [];
            }
        }

        return ['actions' => $actions, 'states' => $states];
    }

    /**
     * Converts triad:submit="..." and simple foreach loops into static HTML + safe DOM bindings.
     *
     * @param list<array{name: string, fn: string, params: list<array{name: string, type: string}>}> $states
     * @return array{0: string, 1: list<array{containerId: string, state: string, tag: string, field: string}>}
     */
    private function compileTemplate(string $html, array $states): array
    {
        $bindings = [];
        $seq = 1;

        // Replace triad:submit="action" with data-triad-action="action"
        $out = preg_replace('/\btriad:submit\s*=\s*"([a-zA-Z0-9_]+)"/', 'data-triad-action="$1"', $html) ?? $html;

        // Compile foreach($state as $item) loops containing a single element with a field slot
        $pattern = '/(<\w+[^>]*>)\s*<\?php\s+foreach\s*\(\s*\$([a-zA-Z_][a-zA-Z0-9_]*)\s+as\s+\$([a-zA-Z_][a-zA-Z0-9_]*)\s*\)\s*:\s*\?>\s*<(\w+)([^>]*)>\s*<\?=\s*(?:e\(\s*)?\$\3\[[\'"]([a-zA-Z0-9_]+)[\'"]\]\s*\)?\s*\?>\s*<\/\4>\s*<\?php\s+endforeach;\s*\?>\s*(<\/\w+>)/s';

        $out = preg_replace_callback($pattern, static function (array $m) use (&$bindings, &$seq): string {
            $openTag = $m[1];
            $stateVar = $m[2];
            $itemTag = $m[4];
            $field = $m[6];
            $closeTag = $m[7];

            $id = 'triad-bind-' . $seq++;
            $bindings[] = [
                'containerId' => $id,
                'state' => $stateVar,
                'tag' => strtolower($itemTag),
                'field' => $field,
            ];

            if (!str_contains($openTag, 'id=')) {
                $openTag = rtrim(substr($openTag, 0, -1)) . ' id="' . $id . '">';
            }
            return $openTag . $closeTag;
        }, $out) ?? $out;

        return [$out, $bindings];
    }

    private function extractTitle(string $html): ?string
    {
        if (preg_match('/<h1[^>]*>(.*?)<\/h1>/is', $html, $m)) {
            return trim(strip_tags($m[1]));
        }
        return null;
    }

    private function wrapHtmlDocument(string $title, string $bodyHtml): string
    {
        $safeTitle = htmlspecialchars($title, ENT_QUOTES | ENT_SUBSTITUTE, 'UTF-8');
        return <<<HTML
<!DOCTYPE html>
<html lang="en">
<head>
  <meta charset="utf-8">
  <meta name="viewport" content="width=device-width, initial-scale=1">
  <title>{$safeTitle}</title>
  <style>
    body { font-family: system-ui, sans-serif; padding: 1.5rem; background: #0f172a; color: #f8fafc; max-width: 720px; margin: 0 auto; }
    form { display: flex; gap: 0.5rem; margin: 1rem 0; }
    input { flex: 1; padding: 0.6rem 0.9rem; font-size: 1rem; border-radius: 6px; border: 0; background: #1e293b; color: #f8fafc; }
    button { padding: 0.6rem 1rem; font-size: 1rem; border-radius: 6px; border: 0; background: #38bdf8; color: #0f172a; font-weight: 600; cursor: pointer; }
    ul { list-style: none; padding: 0; margin: 1rem 0; display: grid; gap: 0.5rem; }
    li { background: #1e293b; padding: 0.7rem 0.9rem; border-radius: 6px; }
    pre { background: #1e293b; padding: 0.7rem; border-radius: 6px; color: #94a3b8; font-size: 0.85rem; }
  </style>
</head>
<body>
{$bodyHtml}
<script src="triad.compiled.js"></script>
</body>
</html>

HTML;
    }

    /**
     * Generates safe DOM-patching JS (createElement + textContent only; never innerHTML).
     *
     * @param list<array{name: string, fn: string, params: list<array{name: string, type: string}>}> $actions
     * @param list<array{name: string, fn: string, params: list<array{name: string, type: string}>}> $states
     * @param list<array{containerId: string, state: string, tag: string, field: string}> $bindings
     */
    private function emitCompiledJs(array $actions, array $states, array $bindings): string
    {
        $bindingsJson = json_encode($bindings, JSON_PRETTY_PRINT | JSON_UNESCAPED_SLASHES);
        $stateNamesJson = json_encode(array_column($states, 'name'), JSON_UNESCAPED_SLASHES);

        return <<<JS
// Generated by `triad compile`. Safe DOM patching only (textContent, never innerHTML).
(function () {
  'use strict';

  const BINDINGS = {$bindingsJson};
  const STATES = {$stateNamesJson};

  function renderState(name, rows) {
    for (const b of BINDINGS) {
      if (b.state !== name) continue;
      const container = document.getElementById(b.containerId);
      if (!container) continue;
      container.replaceChildren();
      if (!Array.isArray(rows)) continue;
      for (const row of rows) {
        const el = document.createElement(b.tag);
        const val = row && typeof row === 'object' ? row[b.field] : row;
        el.textContent = val === null || val === undefined ? '' : String(val);
        container.appendChild(el);
      }
    }
  }

  async function refreshAllStates() {
    if (!window.triad || typeof window.triad.invoke !== 'function') return;
    for (const state of STATES) {
      try {
        const data = await window.triad.invoke('php.' + state, {});
        renderState(state, data);
      } catch (err) {
        console.error('[triad-compiled] state error:', state, err);
      }
    }
  }

  document.addEventListener('submit', async function (ev) {
    const form = ev.target;
    if (!form || !form.hasAttribute || !form.hasAttribute('data-triad-action')) return;
    ev.preventDefault();
    const action = form.getAttribute('data-triad-action');
    const args = {};
    const fd = new FormData(form);
    for (const [k, v] of fd.entries()) {
      args[k] = v;
    }
    try {
      await window.triad.invoke('php.' + action, args);
      form.reset();
      await refreshAllStates();
    } catch (err) {
      console.error('[triad-compiled] action error:', action, err);
    }
  });

  function waitForBridgeAndHydrate(tries) {
    if (window.triad && typeof window.triad.invoke === 'function' && typeof window.__triadNativeSend === 'function') {
      refreshAllStates();
      return;
    }
    if (tries > 0) {
      setTimeout(() => waitForBridgeAndHydrate(tries - 1), 30);
    }
  }

  if (document.readyState === 'loading') {
    document.addEventListener('DOMContentLoaded', () => waitForBridgeAndHydrate(100));
  } else {
    waitForBridgeAndHydrate(100);
  }
})();

JS;
    }

    /**
     * @param list<array{name: string, fn: string, params: list<array{name: string, type: string}>}> $actions
     * @param list<array{name: string, fn: string, params: list<array{name: string, type: string}>}> $states
     * @return array<string, mixed>
     */
    private function emitRoutesLock(array $actions, array $states): array
    {
        $routes = [];
        foreach ($actions as $a) {
            $routes['php.' . $a['name']] = [
                'kind' => 'action',
                'handler' => $a['fn'],
                'params' => $a['params'],
            ];
        }
        foreach ($states as $s) {
            $routes['php.' . $s['name']] = [
                'kind' => 'state',
                'handler' => $s['fn'],
                'params' => $s['params'],
            ];
        }

        return [
            'schema' => 1,
            'generatedBy' => 'triad compile',
            'routes' => $routes,
        ];
    }

    /**
     * @param list<array{name: string, fn: string, params: list<array{name: string, type: string}>}> $actions
     * @param list<array{name: string, fn: string, params: list<array{name: string, type: string}>}> $states
     */
    private function emitMainPhp(string $pagePath, string $appDir, string $title, array $actions, array $states): string
    {
        $relPage = str_replace('\\', '/', substr($pagePath, strlen($appDir) + 1));
        $safeTitle = addslashes($title);
        $binds = '';

        foreach (array_merge($actions, $states) as $entry) {
            $routeName = addslashes($entry['name']);
            $fn = $entry['fn'];
            $argExprs = [];
            foreach ($entry['params'] as $p) {
                $k = addslashes($p['name']);
                $argExprs[] = match ($p['type']) {
                    'string' => "(string)(\$args['{$k}'] ?? '')",
                    'int' => "(int)(\$args['{$k}'] ?? 0)",
                    'float' => "(float)(\$args['{$k}'] ?? 0.0)",
                    'bool' => "(bool)(\$args['{$k}'] ?? false)",
                    default => "\$args['{$k}'] ?? null",
                };
            }
            $callArgs = implode(', ', $argExprs);
            $binds .= "\$view->bind('{$routeName}', static fn(array \$args = []) => {$fn}({$callArgs}));\n";
        }

        $stateInits = '';
        foreach ($states as $s) {
            $stateInits .= "\${$s['name']} = [];\n";
        }

        return <<<PHP
<?php
// Generated by `triad compile`. Do not edit manually.
declare(strict_types=1);

// Load page functions without emitting its static template HTML.
{$stateInits}ob_start();
require __DIR__ . '/{$relPage}';
ob_end_clean();

\$view = new WebView('{$safeTitle}', 960, 640, debug: true);
{$binds}\$view->load('index.html')->run();

PHP;
    }
}
