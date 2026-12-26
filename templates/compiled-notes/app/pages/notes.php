<?php
declare(strict_types=1);

function notesDb(): SQLite3
{
    static $db = null;
    if ($db instanceof SQLite3) {
        return $db;
    }
    $dataDir = getenv('TRIAD_DATA_DIR') ?: sys_get_temp_dir();
    $dbPath = rtrim($dataDir, "/\\") . DIRECTORY_SEPARATOR . 'notes.sqlite';
    $db = new SQLite3($dbPath);
    $db->exec('CREATE TABLE IF NOT EXISTS notes (id INTEGER PRIMARY KEY AUTOINCREMENT, body TEXT NOT NULL, created_at TEXT NOT NULL)');
    return $db;
}

if (!function_exists('e')) {
    function e(mixed $value): string
    {
        return htmlspecialchars((string)$value, ENT_QUOTES | ENT_SUBSTITUTE, 'UTF-8');
    }
}

#[Action('addNote')]
function addNote(string $body): array
{
    $clean = trim($body);
    if ($clean === '') {
        return ['error' => 'Note cannot be empty'];
    }
    $db = notesDb();
    $stmt = $db->prepare('INSERT INTO notes (body, created_at) VALUES (:body, :ts)');
    $stmt->bindValue(':body', $clean, SQLITE3_TEXT);
    $stmt->bindValue(':ts', date('c'), SQLITE3_TEXT);
    $stmt->execute();
    return ['id' => $db->lastInsertRowID(), 'body' => $clean];
}

#[State('notes')]
function listNotes(): array
{
    $res = notesDb()->query('SELECT id, body, created_at FROM notes ORDER BY id DESC');
    $rows = [];
    while ($row = $res->fetchArray(SQLITE3_ASSOC)) {
        $rows[] = $row;
    }
    return $rows;
}
?>
<h1>Triad SQLite Notes</h1>
<form triad:submit="addNote">
  <input name="body" placeholder="Write a note..." required>
  <button type="submit">Add Note</button>
</form>

<ul>
  <?php foreach ($notes as $note): ?>
    <li><?= e($note['body']) ?></li>
  <?php endforeach; ?>
</ul>
