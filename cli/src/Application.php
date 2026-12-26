<?php
declare(strict_types=1);

namespace Triad\Cli;

final class Application
{
    public const VERSION = '0.1.0';

    public function __construct(
        private readonly string $repoRoot,
    ) {}

    /** @param list<string> $argv */
    public function run(array $argv): int
    {
        $command = $argv[1] ?? 'help';
        $args = array_slice($argv, 2);

        return match ($command) {
            'version', '--version', '-V' => $this->cmdVersion(),
            'doctor' => $this->cmdDoctor(),
            'new' => $this->cmdNew($args),
            'compile' => $this->cmdCompile($args),
            'dev' => $this->cmdDev($args),
            'build' => $this->cmdBuild($args),
            'help', '--help', '-h' => $this->cmdHelp(),
            default => $this->unknownCommand($command),
        };
    }

    private function cmdVersion(): int
    {
        echo 'triad ' . self::VERSION . PHP_EOL;
        return 0;
    }

    private function cmdHelp(): int
    {
        echo <<<TXT
Triad CLI v{$this->versionString()} — cross-platform PHP + QuickJS app framework

Usage:
  triad new <name> [--template=hello|notes]   Create a new app project
  triad compile [app-dir]                     Compile app/pages/*.php into HTML/JS/routes.lock.json/main.php
  triad doctor                                Check required build tools
  triad dev [app-dir]                         Run app on Windows host
  triad build <windows|android|ios> [app-dir] Build or generate CI workflow
  triad version                               Print CLI version

TXT;
        return 0;
    }

    private function versionString(): string
    {
        return self::VERSION;
    }

    private function unknownCommand(string $command): int
    {
        fwrite(STDERR, "Unknown command: {$command}\nRun `triad help` for usage.\n");
        return 1;
    }

    private function cmdDoctor(): int
    {
        $checks = [
            'php' => 'php -v',
            'composer' => 'composer --version',
            'git' => 'git --version',
            'cmake' => 'cmake --version',
            'ninja' => 'ninja --version',
            'gh' => 'gh --version',
        ];

        echo "Triad doctor (" . PHP_OS_FAMILY . ")\n";
        echo str_repeat('-', 48) . "\n";

        $missing = 0;
        foreach ($checks as $tool => $cmd) {
            $output = [];
            $code = 1;
            @exec($cmd . ' 2>&1', $output, $code);
            if ($code === 0) {
                $first = trim($output[0] ?? 'OK');
                printf("  [OK]      %-10s %s\n", $tool, $first);
            } else {
                printf("  [MISSING] %-10s\n", $tool);
                $missing++;
            }
        }

        if (PHP_OS_FAMILY === 'Windows') {
            $sdk = getenv('ANDROID_HOME') ?: getenv('ANDROID_SDK_ROOT') ?: 'C:\\Android\\sdk';
            $hasSdk = is_dir($sdk);
            printf("  [%s] %-10s %s\n", $hasSdk ? 'OK     ' : 'MISSING', 'android', $sdk);
            if (!$hasSdk) {
                $missing++;
            }
        }

        echo str_repeat('-', 48) . "\n";
        return $missing === 0 ? 0 : 1;
    }

    /** @param list<string> $args */
    private function cmdNew(array $args): int
    {
        $name = null;
        $template = 'hello';

        foreach ($args as $arg) {
            if (str_starts_with($arg, '--template=')) {
                $template = substr($arg, strlen('--template='));
            } elseif ($name === null) {
                $name = $arg;
            }
        }

        if ($name === null || !preg_match('/^[a-zA-Z0-9._-]+$/', $name)) {
            fwrite(STDERR, "Usage: triad new <name> [--template=hello|notes]\n");
            return 1;
        }

        $src = $this->repoRoot . DIRECTORY_SEPARATOR . 'templates' . DIRECTORY_SEPARATOR . $template;
        if (!is_dir($src)) {
            fwrite(STDERR, "Template not found: {$template}\n");
            return 1;
        }

        $dst = getcwd() . DIRECTORY_SEPARATOR . $name;
        if (file_exists($dst)) {
            fwrite(STDERR, "Destination already exists: {$dst}\n");
            return 1;
        }

        $this->copyDir($src, $dst);
        echo "Created Triad app '{$name}' from template '{$template}' at {$dst}\n";
        return 0;
    }

    /** @param list<string> $args */
    private function cmdCompile(array $args): int
    {
        $appDir = $args[0] ?? (getcwd() . DIRECTORY_SEPARATOR . 'app');
        $compiler = new Compiler();
        try {
            $result = $compiler->compileApp($appDir);
        } catch (\Throwable $e) {
            fwrite(STDERR, 'Compile failed: ' . $e->getMessage() . PHP_EOL);
            return 1;
        }

        echo "Compiled {$result['page']} ({$result['actions']} actions, {$result['states']} states)\n";
        foreach ($result['outputs'] as $out) {
            echo "  -> {$out}\n";
        }
        return 0;
    }

    /** @param list<string> $args */
    private function cmdDev(array $args): int
    {
        if (PHP_OS_FAMILY !== 'Windows') {
            fwrite(STDERR, "triad dev currently launches the Windows host. On macOS/Linux use platform CI workflows.\n");
            return 1;
        }

        $appDir = $args[0] ?? (getcwd() . DIRECTORY_SEPARATOR . 'app');
        $exe = $this->repoRoot . DIRECTORY_SEPARATOR . 'build' . DIRECTORY_SEPARATOR . 'windows'
            . DIRECTORY_SEPARATOR . 'platform' . DIRECTORY_SEPARATOR . 'windows'
            . DIRECTORY_SEPARATOR . 'triad_windows.exe';

        if (!is_file($exe)) {
            fwrite(STDERR, "Host binary not found: {$exe}\nBuild it first with `triad build windows`.\n");
            return 1;
        }

        passthru(escapeshellarg($exe) . ' ' . escapeshellarg($appDir), $code);
        return $code;
    }

    /** @param list<string> $args */
    private function cmdBuild(array $args): int
    {
        $target = strtolower($args[0] ?? '');
        return match ($target) {
            'ios' => $this->cmdBuildIosWorkflow($args[1] ?? getcwd()),
            'windows' => $this->printBuildHint('windows', 'cmake -S . -B build/windows -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build build/windows'),
            'android' => $this->printBuildHint('android', 'cmake -S . -B build/android-arm64-v8a -G Ninja -DCMAKE_TOOLCHAIN_FILE=$ANDROID_NDK_HOME/build/cmake/android.toolchain.cmake -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-28 -DCMAKE_BUILD_TYPE=Release && cmake --build build/android-arm64-v8a --target triad_android'),
            default => (function (): int {
                fwrite(STDERR, "Usage: triad build <windows|android|ios> [project-dir]\n");
                return 1;
            })(),
        };
    }

    private function printBuildHint(string $target, string $cmd): int
    {
        echo "Build command for {$target}:\n  {$cmd}\n";
        return 0;
    }

    private function cmdBuildIosWorkflow(string $projectDir): int
    {
        $wfDir = rtrim($projectDir, '/\\') . DIRECTORY_SEPARATOR . '.github' . DIRECTORY_SEPARATOR . 'workflows';
        if (!is_dir($wfDir) && !mkdir($wfDir, 0775, true) && !is_dir($wfDir)) {
            fwrite(STDERR, "Failed to create directory: {$wfDir}\n");
            return 1;
        }

        $wfPath = $wfDir . DIRECTORY_SEPARATOR . 'triad-ios-build.yml';
        $yaml = <<<YAML
name: Triad iOS Build

on:
  workflow_dispatch:
  push:
    branches: [main]

jobs:
  ios-sim-build:
    runs-on: macos-15
    steps:
      - uses: actions/checkout@v4
        with:
          submodules: recursive
      - name: Install build tools
        run: brew install autoconf automake libtool bison re2c pkg-config cmake ninja
      - name: Build libphp (sim-arm64)
        run: PATH="/opt/homebrew/opt/bison/bin:\$PATH" bash tools/php/ios.sh sim-arm64
      - name: Build libtriad_ios.a
        run: |
          cmake -S . -B build/ios-sim-arm64 -G Ninja \
            -DCMAKE_SYSTEM_NAME=iOS \
            -DCMAKE_OSX_SYSROOT=iphonesimulator \
            -DCMAKE_OSX_ARCHITECTURES=arm64 \
            -DCMAKE_OSX_DEPLOYMENT_TARGET=16.0 \
            -DCMAKE_BUILD_TYPE=Release
          cmake --build build/ios-sim-arm64 --target triad_ios
YAML;

        file_put_contents($wfPath, $yaml . "\n");
        echo "Generated iOS CI workflow at {$wfPath}\n";
        return 0;
    }

    private function copyDir(string $src, string $dst): void
    {
        if (!is_dir($dst)) {
            mkdir($dst, 0775, true);
        }
        $it = new \RecursiveIteratorIterator(
            new \RecursiveDirectoryIterator($src, \FilesystemIterator::SKIP_DOTS),
            \RecursiveIteratorIterator::SELF_FIRST
        );
        foreach ($it as $item) {
            $rel = substr($item->getPathname(), strlen($src) + 1);
            $target = $dst . DIRECTORY_SEPARATOR . $rel;
            if ($item->isDir()) {
                if (!is_dir($target)) {
                    mkdir($target, 0775, true);
                }
            } else {
                copy($item->getPathname(), $target);
            }
        }
    }
}
