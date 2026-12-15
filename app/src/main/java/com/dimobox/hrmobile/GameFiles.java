package com.dimobox.hrmobile;

import android.content.ContentResolver;
import android.content.Context;
import android.database.Cursor;
import android.net.Uri;
import android.os.ParcelFileDescriptor;
import android.provider.DocumentsContract;
import android.provider.DocumentsContract.Document;
import android.system.ErrnoException;
import android.system.Os;
import android.system.OsConstants;

import java.io.File;
import java.io.FileDescriptor;
import java.io.IOException;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.util.TreeMap;

/** Direct children of a user-selected SAF tree or the app's external files directory. */
final class GameFiles {
    final int count;
    final String label;
    final long bytes;
    private final Archive[] files;

    private static final class Archive {
        final String name;
        final File file;
        final Uri uri;
        long length;

        Archive(String name, File file, Uri uri) {
            this.name = name;
            this.file = file;
            this.uri = uri;
        }

        ParcelFileDescriptor open(Context context) throws IOException {
            try {
                ParcelFileDescriptor pfd = file != null
                        ? ParcelFileDescriptor.open(file, ParcelFileDescriptor.MODE_READ_ONLY)
                        : context.getContentResolver().openFileDescriptor(uri, "r");
                if (pfd == null) throw new IOException();
                return pfd;
            } catch (IOException | RuntimeException e) {
                throw new IOException("Не удалось открыть " + name + ". Выберите папку заново.", e);
            }
        }
    }

    private GameFiles(String label, Archive[] files, long bytes) {
        this.label = label;
        this.files = files;
        this.count = files.length;
        this.bytes = bytes;
    }

    private static boolean matches(String name) {
        return name != null && name.startsWith("pc_arch_") && name.endsWith(".bin");
    }

    private static String folderName(ContentResolver resolver, Uri tree, String id) {
        Uri folder = DocumentsContract.buildDocumentUriUsingTree(tree, id);
        try (Cursor c = resolver.query(folder, new String[]{Document.COLUMN_DISPLAY_NAME},
                null, null, null)) {
            if (c != null && c.moveToFirst() && !c.isNull(0)) {
                String name = c.getString(0).trim();
                if (!name.isEmpty()) return name;
            }
        } catch (RuntimeException ignored) {
            // Some providers support listing children but omit the tree's display name.
        }
        String leaf = id.substring(1 + Math.max(id.lastIndexOf('/'), id.lastIndexOf(':')));
        return leaf.isEmpty() ? "Выбранная папка" : leaf;
    }

    private static String listTree(ContentResolver resolver, Uri tree, TreeMap<String, Archive> files)
            throws IOException {
        if (!ContentResolver.SCHEME_CONTENT.equals(tree.getScheme()) || !DocumentsContract.isTreeUri(tree))
            throw new IOException("Выберите папку с архивами игры.");
        String id = DocumentsContract.getTreeDocumentId(tree);
        Uri children = DocumentsContract.buildChildDocumentsUriUsingTree(tree, id);
        String[] columns = {Document.COLUMN_DOCUMENT_ID, Document.COLUMN_DISPLAY_NAME, Document.COLUMN_MIME_TYPE};
        try (Cursor c = resolver.query(children, columns, null, null, null)) {
            if (c == null) throw new IOException("Папка недоступна. Выберите её заново.");
            int doc = c.getColumnIndexOrThrow(columns[0]);
            int display = c.getColumnIndexOrThrow(columns[1]);
            int type = c.getColumnIndex(columns[2]);
            while (c.moveToNext()) {
                String name = c.getString(display);
                if (!matches(name) || (type >= 0 && Document.MIME_TYPE_DIR.equals(c.getString(type))))
                    continue;
                Uri child = DocumentsContract.buildDocumentUriUsingTree(tree, c.getString(doc));
                if (files.put(name, new Archive(name, null, child)) != null)
                    throw new IOException("В папке два файла с именем " + name);
            }
            if (c.getExtras().getBoolean(DocumentsContract.EXTRA_LOADING, false))
                throw new IOException("Список файлов ещё загружается. Повторите проверку.");
        }
        return folderName(resolver, tree, id);
    }

    // Both scan and detach perform I/O. Run off the UI thread.
    static GameFiles scan(Context context, String tree) throws IOException {
        // Same case-sensitive order as Archives::open. The first archive wins on duplicate assets.
        TreeMap<String, Archive> files = new TreeMap<>();
        String label;
        try {
            if (tree == null || tree.isEmpty()) {
                File root = context.getExternalFilesDir(null);
                File[] children = root != null ? root.listFiles() : null;
                if (children == null) throw new IOException("Папка приложения недоступна.");
                label = root.getAbsolutePath();
                for (File child : children) {
                    String name = child.getName();
                    if (matches(name) && child.isFile())
                        files.put(name, new Archive(name, child, null));
                }
            } else {
                label = listTree(context.getContentResolver(), Uri.parse(tree), files);
            }
        } catch (RuntimeException e) {
            throw new IOException("Нет доступа к папке. Выберите её заново.", e);
        }
        if (files.isEmpty()) throw new IOException("Выберите папку, где лежат файлы pc_arch_*.bin.");
        for (String required : new String[]{"pc_arch_scripts.bin", "pc_arch_level2.bin"}) {
            if (!files.containsKey(required)) throw new IOException("В папке нет " + required);
        }
        long total = 0;
        for (Archive a : files.values()) {
            try (ParcelFileDescriptor pfd = a.open(context)) {
                a.length = validate(pfd.getFileDescriptor(), a.name);
                if (a.length > Long.MAX_VALUE - total) throw new IOException("Неверный размер " + a.name);
                total += a.length;
            }
        }
        return new GameFiles(label, files.values().toArray(new Archive[0]), total);
    }

    private static void readAt(FileDescriptor fd, byte[] buffer, long offset, String name)
            throws IOException, ErrnoException {
        int pos = 0;
        while (pos < buffer.length) {
            int n = Os.pread(fd, buffer, pos, buffer.length - pos, offset + pos);
            if (n <= 0) throw new IOException("Неполный заголовок " + name);
            pos += n;
        }
    }

    private static long validate(FileDescriptor fd, String name) throws IOException {
        try {
            long size = Os.lseek(fd, 0, OsConstants.SEEK_END);
            Os.lseek(fd, 0, OsConstants.SEEK_SET);
            byte[] header = new byte[8];
            readAt(fd, header, 0, name);
            ByteBuffer h = ByteBuffer.wrap(header).order(ByteOrder.LITTLE_ENDIAN);
            int entries = h.getInt(), length = h.getInt();
            // u32 count, then {u32 nameLen, name, u32 us, u32 cs, u64 offset, u64 time}.
            // The archive data starts four bytes after the directory. C++ checks all entries.
            long minimumBase = 4L + 29L * entries + length - 1;
            if (entries <= 0 || entries > 262144 || length < 1 || length > 4096 ||
                    size < minimumBase + 4)
                throw new IOException("Неверный заголовок " + name);
            byte[] first = new byte[16];
            readAt(fd, first, 8L + length, name);
            ByteBuffer r = ByteBuffer.wrap(first).order(ByteOrder.LITTLE_ENDIAN);
            long unpacked = r.getInt() & 0xffffffffL, packed = r.getInt() & 0xffffffffL;
            long offset = r.getLong();
            if (offset < 0 || offset > size - minimumBase - 4 - (packed != 0 ? packed : unpacked))
                throw new IOException("Архив повреждён или загружен не полностью. " + name);
            return size;
        } catch (ErrnoException e) {
            throw new IOException("Нужен произвольный доступ к " + name + ". Выберите локальную папку.", e);
        }
    }

    /** Caller owns every returned descriptor and must transfer it to C++ or close it. */
    public int[] detach(Context context) throws IOException {
        int[] fds = new int[count];
        int opened = 0;
        boolean transferred = false;
        try {
            for (Archive a : files) {
                try (ParcelFileDescriptor pfd = a.open(context)) {
                    if (validate(pfd.getFileDescriptor(), a.name) != a.length)
                        throw new IOException("Файл изменился. Проверьте папку заново. " + a.name);
                    int raw = pfd.detachFd();
                    if (raw < 0) throw new IOException("Не удалось передать " + a.name);
                    fds[opened++] = raw;
                }
            }
            transferred = true;
            return fds;
        } catch (RuntimeException e) {
            throw new IOException("Не удалось передать архивы игре. Проверьте папку.", e);
        } finally {
            if (!transferred) {
                for (int i = 0; i < opened; ++i) {
                    try {
                        ParcelFileDescriptor.adoptFd(fds[i]).close();
                    } catch (IOException | RuntimeException ignored) {
                        // Continue closing the other detached descriptors.
                    }
                }
            }
        }
    }
}
