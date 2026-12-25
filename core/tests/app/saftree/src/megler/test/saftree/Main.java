package megler.test.saftree;

import android.app.Activity;
import android.content.ContentResolver;
import android.content.Intent;
import android.database.Cursor;
import android.net.Uri;
import android.os.Bundle;
import android.os.storage.StorageManager;
import android.provider.DocumentsContract;
import android.provider.DocumentsContract.Document;
import android.view.View;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.ArrayList;
import java.util.Collections;
import java.util.UUID;

/** Interactive counterpart to pickers' simulated OPEN_DOCUMENT_TREE on a real device. */
public class Main extends Activity {
    private TextView report;
    private Button choose;
    private final ArrayList<Uri> created = new ArrayList<>();
    private String step;

    @Override public void onCreate(Bundle state) {
        super.onCreate(state);
        LinearLayout panel = new LinearLayout(this);
        panel.setOrientation(LinearLayout.VERTICAL);
        int pad = (int) (16 * getResources().getDisplayMetrics().density);
        panel.setPadding(pad, pad, pad, pad);
        ScrollView scroll = new ScrollView(this);
        scroll.addView(panel);
        choose = new Button(this);
        choose.setText("选择测试文件夹");
        panel.addView(choose);
        report = new TextView(this);
        report.setTextSize(17);
        panel.addView(report);
        setContentView(scroll);
        choose.setEnabled(false);
        try {
            final Intent pick = getSystemService(StorageManager.class).getPrimaryStorageVolume().createOpenDocumentTreeIntent();
            Uri initial = pick.getParcelableExtra(DocumentsContract.EXTRA_INITIAL_URI);
            require(DocumentsContract.buildRootUri("com.android.externalstorage.documents", "primary").equals(initial)
                    && pick.getBooleanExtra("android.provider.extra.SHOW_ADVANCED", false), "初始 URI 异常");
            report.setText("✓ 存储卷初始 URI\n请选择空目录。测试将创建临时文件并在结束时清理。若提示已添加，请完全关闭 Megler SAF，重新打开后再次选择同一目录。");
            choose.setOnClickListener(new View.OnClickListener() {
                @Override public void onClick(View v) { startActivityForResult(pick, 1); }
            });
            choose.setEnabled(true);
        } catch (Exception e) { report.setText("存储卷失败 " + e); }
    }

    @Override protected void onActivityResult(int request, int result, Intent data) {
        super.onActivityResult(request, result, data);
        if (request != 1) return;
        if (result != RESULT_OK || data == null || data.getData() == null) {
            report.setText("未返回目录。若刚添加，请完全关闭 Megler SAF，重新打开并选择同一目录。");
            return;
        }
        final Uri tree = data.getData();
        choose.setEnabled(false);
        report.setText("✓ 收到目录 URI\n");
        new Thread(new Runnable() {
            @Override public void run() {
                boolean passed = false;
                try {
                    runChecks(tree);
                    passed = true;
                } catch (Exception e) { line("失败 " + step + "  " + e); }
                finally {
                    Collections.reverse(created);
                    for (Uri u : created) {
                        try {
                            if (empty(u) && DocumentsContract.deleteDocument(getContentResolver(), u)) continue;
                        } catch (Exception ignored) {}
                        passed = false;
                        line("未清理 " + u.getLastPathSegment());
                    }
                    created.clear();
                    if (passed) line("✓ 清理完成，全部通过");
                    runOnUiThread(new Runnable() {
                        @Override public void run() { choose.setEnabled(true); }
                    });
                }
            }
        }, "SAF-test").start();
    }

    private void line(final String text) {
        runOnUiThread(new Runnable() {
            @Override public void run() { report.setText(report.getText().toString() + text + "\n"); }
        });
    }

    private static void require(boolean ok, String reason) throws IOException {
        if (!ok) throw new IOException(reason);
    }

    // Never recursively remove a directory containing anything left by another writer.
    private boolean empty(Uri u) {
        if (!Document.MIME_TYPE_DIR.equals(getContentResolver().getType(u))) return false;
        Uri children = DocumentsContract.buildChildDocumentsUriUsingTree(u, DocumentsContract.getDocumentId(u));
        try (Cursor c = getContentResolver().query(children, new String[]{Document.COLUMN_DOCUMENT_ID}, null, null, null)) {
            return c != null && c.getCount() == 0;
        }
    }

    private Uri make(Uri parent, String type, String name) throws IOException {
        step = "创建 " + name;
        Uri u = DocumentsContract.createDocument(getContentResolver(), parent, type, name);
        require(u != null, "没有返回 URI");
        if (type.equals(Document.MIME_TYPE_DIR)) created.add(u);
        return u;
    }

    private void runChecks(Uri tree) throws Exception {
        ContentResolver r = getContentResolver();
        step = "查询目录";
        Uri root = DocumentsContract.buildDocumentUriUsingTree(tree, DocumentsContract.getTreeDocumentId(tree));
        try (Cursor c = r.query(root, new String[]{Document.COLUMN_DISPLAY_NAME, Document.COLUMN_MIME_TYPE}, null, null, null)) {
            require(c != null && c.moveToFirst() && c.getString(0) != null && Document.MIME_TYPE_DIR.equals(c.getString(1)), "目录元数据缺失");
        }
        line("✓ 目录名称和类型");
        Uri dir = make(root, Document.MIME_TYPE_DIR, "Megler SAF-" + UUID.randomUUID().toString());
        Uri sub = make(dir, Document.MIME_TYPE_DIR, "SYSTEM");
        line("✓ 嵌套目录");
        for (String name : new String[]{".nomedia", "ppsspp.ini", "trigwars_main.mod", "中文 存档"}) {
            Uri file = make(sub, "application/octet-stream", name);
            try {
                Uri expected = DocumentsContract.buildDocumentUriUsingTree(tree, DocumentsContract.getDocumentId(sub) + "/" + name);
                require(expected.equals(file), "文件被改名 " + file.getLastPathSegment());
                step = "写入 " + name;
                try (OutputStream out = r.openOutputStream(file)) { out.write(42); }
                step = "读回 " + name;
                try (InputStream in = r.openInputStream(expected)) { require(in.read() == 42, "内容不一致"); }
                if ("ppsspp.ini".equals(name)) {
                    step = "移动文件";
                    Uri moved = DocumentsContract.moveDocument(r, file, sub, dir);
                    require(moved != null, "移动未返回 URI");
                    file = moved;
                    try (InputStream in = r.openInputStream(file)) { require(in.read() == 42, "移动后内容不一致"); }
                    line("✓ 移动并读回");
                }
            } finally {
                require(DocumentsContract.deleteDocument(r, file), "文件清理失败");
            }
            line("✓ " + name);
        }
    }
}
