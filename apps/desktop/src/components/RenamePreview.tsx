import { Modal } from "./Modal";
import { useI18n } from "../i18n";
import { useNavigationStore } from "../stores/navigation";

// The rename preview is the contract: what is listed here is exactly what the
// apply step writes. Each file shows the lines that change, and the footer says
// how many files and edits are affected.
export function RenamePreview() {
  const { t } = useI18n();
  const rename = useNavigationStore((state) => state.rename);
  const busy = useNavigationStore((state) => state.renameBusy);
  const cancel = useNavigationStore((state) => state.cancelRename);
  const apply = useNavigationStore((state) => state.applyRename);

  if (!rename) return null;

  const totalEdits = rename.files.reduce((sum, file) => sum + file.editCount, 0);

  return (
    <Modal
      title={t("nav.renameTitle", { name: rename.newName })}
      onClose={() => {
        if (!busy) cancel();
      }}
      wide
      footer={
        <>
          <span className="rename-summary">
            {t("nav.renameSummary", { files: rename.files.length, edits: totalEdits })}
          </span>
          <button
            type="button"
            className="secondary-button"
            onClick={cancel}
            disabled={busy}
          >
            {t("common.cancel")}
          </button>
          <button
            type="button"
            className="primary-button"
            disabled={busy}
            onClick={() => void apply()}
          >
            {t("nav.renameApply")}
          </button>
        </>
      }
    >
      <div className="rename-preview">
        {rename.files.map((file) => (
          <div className="rename-file" key={file.path}>
            <div className="rename-file-head">
              <span className="rename-file-path">{file.path}</span>
              <span className="scm-chip">{file.editCount}</span>
            </div>
            {file.lines.map((line) => (
              <div className="rename-line" key={`${file.path}-${line.line}`}>
                <span className="rename-line-number">{line.line}</span>
                <code className="rename-before">{line.before}</code>
                <code className="rename-after">{line.after}</code>
              </div>
            ))}
            {file.lines.length === 0 ? (
              <div className="scm-empty">{t("nav.renameNoVisibleLines")}</div>
            ) : null}
          </div>
        ))}
      </div>
    </Modal>
  );
}
