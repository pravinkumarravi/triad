<?php
$dataDir = getenv('TRIAD_DATA_DIR') ?: sys_get_temp_dir();
$dbPath = rtrim($dataDir, "/\\") . DIRECTORY_SEPARATOR . 'notes.sqlite';
$db = new SQLite3($dbPath);
$db->exec('CREATE TABLE IF NOT EXISTS notes (id INTEGER PRIMARY KEY AUTOINCREMENT, body TEXT NOT NULL, created_at TEXT NOT NULL)');

$view = new WebView('Triad Notes', 960, 640, debug: true);

$view->bind('listNotes', function () use ($db): array {
    $res = $db->query('SELECT id, body, created_at FROM notes ORDER BY id DESC');
    $rows = [];
    while ($row = $res->fetchArray(SQLITE3_ASSOC)) {
        $rows[] = $row;
    }
    return $rows;
});

$view->bind('addNote', function (array $args) use ($db): array {
    $body = trim((string)($args['body'] ?? ''));
    if ($body === '') {
        return ['error' => 'Note cannot be empty'];
    }
    $stmt = $db->prepare('INSERT INTO notes (body, created_at) VALUES (:body, :ts)');
    $stmt->bindValue(':body', $body, SQLITE3_TEXT);
    $stmt->bindValue(':ts', date('c'), SQLITE3_TEXT);
    $stmt->execute();
    return ['id' => $db->lastInsertRowID(), 'body' => $body];
});

$view->bind('deleteNote', function (array $args) use ($db): bool {
    $id = (int)($args['id'] ?? 0);
    $stmt = $db->prepare('DELETE FROM notes WHERE id = :id');
    $stmt->bindValue(':id', $id, SQLITE3_INTEGER);
    return $stmt->execute() !== false;
});

$view->onRequest(function (array $req): array {
    return ['status' => 200, 'path' => $req['path'] ?? '/', 'body' => 'Dynamic response from PHP'];
});

$view->load('index.html')->run();
