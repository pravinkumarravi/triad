<?php
$view = new WebView('Demo', 900, 600, debug: true);
$view->bind('greet', fn(array $args) => 'Hello, ' . ($args['name'] ?? 'World') . ' from PHP ' . PHP_VERSION)
     ->load('index.html')
     ->run();
