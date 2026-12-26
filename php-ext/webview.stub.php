<?php

/** @generate-class-entries */
final class WebView
{
    public const int SIZE_NONE = 0;
    public const int SIZE_MIN = 1;
    public const int SIZE_MAX = 2;
    public const int SIZE_FIXED = 3;

    public function __construct(string $title = '', int $width = 1024, int $height = 768, bool $debug = false) {}

    public function setTitle(string $title): static {}
    public function getTitle(): string {}
    public function setSize(int $width, int $height, int $hint = WebView::SIZE_NONE): static {}
    public function load(string $asset): static {}
    public function navigate(string $url): static {}
    public function setHtml(string $html): static {}
    public function eval(string $js): void {}
    public function bind(string $name, callable $handler): static {}
    public function unbind(string $name): void {}
    public function onRequest(callable $handler): static {}
    public function on(string $event, callable $handler): static {}
    public function emit(string $event, mixed $data = null): void {}
    public function run(): void {}
    public function close(): void {}
    public static function platform(): string {}
    public static function supports(string $capability): bool {}
}
