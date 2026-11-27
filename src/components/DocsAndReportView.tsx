import { useEffect, useState } from 'react';
import { Download, ExternalLink, Printer } from 'lucide-react';
import type { ProjectId } from '../types';

interface Props {
  project: ProjectId;
}

const DOC_TABS = [
  { id: 'SRS.md', label: 'SRS / ТЗ' },
  { id: 'ARCHITECTURE_UML.md', label: 'UML и C4' },
  { id: 'DATABASE_ER.md', label: 'ER-схема SQLite' },
  { id: 'ALGORITHMS.md', label: 'Алгоритмы и метрики' },
  { id: 'TEST_AND_BENCHMARK_REPORT.md', label: 'Отчёт о тестах' },
  { id: 'BUILD_AND_RUN.md', label: 'Сборка и запуск' },
] as const;

export function DocsAndReportView({ project }: Props) {
  const [activeDoc, setActiveDoc] = useState<string>('SRS.md');
  const [content, setContent] = useState<string>('');
  const [loading, setLoading] = useState<boolean>(false);
  const [downloading, setDownloading] = useState<'zip' | 'tar.gz' | null>(null);
  const [downloadErr, setDownloadErr] = useState<string | null>(null);

  const handleDownloadArchive = async (format: 'zip' | 'tar.gz') => {
    setDownloading(format);
    setDownloadErr(null);
    try {
      const res = await fetch(`/api/download-archive?format=${format}`);
      if (!res.ok) {
        throw new Error(`Сервер вернул статус ${res.status}`);
      }
      const buf = await res.arrayBuffer();
      const bytes = new Uint8Array(buf);
      const validZip = format === 'zip' && bytes.length > 4 && bytes[0] === 0x50 && bytes[1] === 0x4b;
      const validTar = format === 'tar.gz' && bytes.length > 4 && bytes[0] === 0x1f && bytes[1] === 0x8b;
      if (!validZip && !validTar) {
        throw new Error('Получен некорректный ответ вместо бинарного архива.');
      }
      const blob = new Blob([buf], {
        type: format === 'zip' ? 'application/zip' : 'application/gzip',
      });
      const url = URL.createObjectURL(blob);
      const a = document.createElement('a');
      a.href = url;
      a.download = `ProcessWeaver_TRPO_122ISP.${format}`;
      document.body.appendChild(a);
      a.click();
      a.remove();
      setTimeout(() => URL.revokeObjectURL(url), 5000);
    } catch (e: unknown) {
      setDownloadErr(e instanceof Error ? e.message : 'Ошибка скачивания архива');
    } finally {
      setDownloading(null);
    }
  };

  useEffect(() => {
    let cancelled = false;
    setLoading(true);
    fetch(`/api/docs/${activeDoc}`)
      .then((r) => r.json())
      .then((d) => {
        if (!cancelled) setContent(d.content ?? 'Документ ещё не сформирован.');
      })
      .catch(() => {
        if (!cancelled) setContent('Не удалось загрузить документ.');
      })
      .finally(() => {
        if (!cancelled) setLoading(false);
      });
    return () => {
      cancelled = true;
    };
  }, [activeDoc]);

  return (
    <div className="space-y-6">
      <div className="flex flex-wrap items-center justify-between gap-4 border-b border-slate-200 pb-4">
        <div>
          <h2 className="text-xl font-semibold text-slate-900">Инженерные артефакты ТРПО и экспорт отчёта</h2>
          <p className="mt-1 text-sm text-slate-600">
            Проектная документация (SRS, UML, ER, алгоритмы, тесты) и экспорт итоговых отчётов в HTML/PDF.
          </p>
        </div>

        <div className="flex flex-wrap items-center gap-2">
          <button
            type="button"
            disabled={downloading !== null}
            onClick={() => handleDownloadArchive('zip')}
            className="inline-flex items-center gap-1.5 rounded-md border border-slate-200 bg-white px-3 py-2 text-xs font-medium text-slate-800 hover:bg-slate-50 disabled:opacity-60 whitespace-nowrap shrink-0"
          >
            <Download className="h-3.5 w-3.5" />
            {downloading === 'zip' ? 'Сборка ZIP...' : 'Скачать (.zip)'}
          </button>
          <button
            type="button"
            disabled={downloading !== null}
            onClick={() => handleDownloadArchive('tar.gz')}
            className="inline-flex items-center gap-1.5 rounded-md border border-slate-200 bg-white px-3 py-2 text-xs font-medium text-slate-800 hover:bg-slate-50 disabled:opacity-60 whitespace-nowrap shrink-0"
          >
            <Download className="h-3.5 w-3.5" />
            {downloading === 'tar.gz' ? 'Сборка TAR.GZ...' : 'Скачать (.tar.gz)'}
          </button>
          <a
            href={`/api/report/${project}`}
            target="_blank"
            rel="noreferrer"
            className="inline-flex items-center gap-1.5 rounded-md border border-slate-200 bg-white px-3 py-2 text-xs font-medium text-slate-800 hover:bg-slate-50 whitespace-nowrap shrink-0"
          >
            <ExternalLink className="h-3.5 w-3.5" />
            Открыть HTML-отчёт
          </a>
          <button
            type="button"
            onClick={() => window.print()}
            className="inline-flex items-center gap-1.5 rounded-md bg-blue-700 px-3 py-2 text-xs font-medium text-white hover:bg-blue-800 whitespace-nowrap shrink-0"
          >
            <Printer className="h-3.5 w-3.5" />
            Экспорт в PDF
          </button>
        </div>
      </div>

      {downloadErr && (
        <div className="rounded-md border border-red-200 bg-red-50 px-4 py-2.5 text-xs text-red-800">
          {downloadErr}
        </div>
      )}

      <div className="flex flex-wrap items-center gap-1 rounded-lg bg-slate-100 p-1">
        {DOC_TABS.map((tab) => (
          <button
            key={tab.id}
            type="button"
            onClick={() => setActiveDoc(tab.id)}
            className={`whitespace-nowrap shrink-0 rounded-md px-3 py-1.5 text-xs font-medium transition-colors ${
              activeDoc === tab.id ? 'bg-white text-slate-900 shadow-sm' : 'text-slate-600 hover:text-slate-900'
            }`}
          >
            {tab.label}
          </button>
        ))}
      </div>

      <div className="rounded-lg border border-slate-200 bg-white p-6">
        {loading ? (
          <div className="py-12 text-center text-xs text-slate-500">Загрузка документа...</div>
        ) : (
          <pre className="whitespace-pre-wrap font-mono text-xs leading-relaxed text-slate-800">{content}</pre>
        )}
      </div>
    </div>
  );
}
