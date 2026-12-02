import { useEffect, useRef, useState } from 'react';
import type { AnchorHTMLAttributes, ReactNode } from 'react';
import { AlertCircle, CheckCircle2, Eye, EyeOff, Layers, PackageOpen, X } from 'lucide-react';
import { workspaceUrl } from './api';

export type Navigate = (params: URLSearchParams, replace?: boolean) => void;

export function RouteLink({ params, navigate, children, ...props }: Omit<AnchorHTMLAttributes<HTMLAnchorElement>, 'href'> & {
  params: URLSearchParams;
  navigate: Navigate;
}) {
  return <a href={workspaceUrl(params)} {...props} onClick={event => {
    if (event.button === 0 && !event.metaKey && !event.ctrlKey && !event.altKey && !event.shiftKey) {
      event.preventDefault();
      navigate(params);
    }
  }}>{children}</a>;
}

export function Brand() {
  return <div className="brand">
    <span className="brand-mark"><Layers size={22} aria-hidden="true" /></span>
    <span><strong>简助手</strong><small>发布后台</small></span>
  </div>;
}

export function Notice({ text, error = false }: { text: string; error?: boolean }) {
  const Icon = error ? AlertCircle : CheckCircle2;
  return <div className={`notice ${error ? 'notice-error' : 'notice-success'}`} role={error ? 'alert' : 'status'}>
    <Icon size={19} aria-hidden="true" /><span>{text}</span>
  </div>;
}

export function Status({ children, tone = 'neutral' }: { children: ReactNode; tone?: 'neutral' | 'success' | 'accent' | 'danger' }) {
  return <span className={`badge badge-${tone}`}><span className="status-dot" />{children}</span>;
}

export function Empty({ title, description }: { title: string; description: string }) {
  return <div className="empty"><span><PackageOpen size={26} aria-hidden="true" /></span>
    <strong>{title}</strong><p>{description}</p>
  </div>;
}

export function Table({ headers, children }: { headers: string[]; children: ReactNode }) {
  return <table role="table" className="data-table">
    <thead role="rowgroup"><tr role="row">{headers.map(header => <th key={header} scope="col">{header}</th>)}</tr></thead>
    <tbody role="rowgroup">{children}</tbody>
  </table>;
}

export function Cell({ label, children }: { label: string; children: ReactNode }) {
  return <td role="cell" data-label={label}><div className="cell-content">{children}</div></td>;
}

export function Password({ id, name = 'password', current = false }: { id: string; name?: string; current?: boolean }) {
  const [visible, setVisible] = useState(false);
  const Icon = visible ? EyeOff : Eye;
  return <div className="password-field">
    <input id={id} name={name} type={visible ? 'text' : 'password'} required minLength={current ? undefined : 14}
      maxLength={128} autoComplete={current ? 'current-password' : 'new-password'} aria-describedby={current ? undefined : `${id}-help`} />
    <button type="button" className="icon-button" onClick={() => setVisible(!visible)} aria-controls={id}
      aria-label={visible ? '隐藏密码' : '显示密码'}><Icon size={18} aria-hidden="true" /></button>
  </div>;
}

export function Modal({ title, description, busy = false, onClose, children }: {
  title: string; description: string; busy?: boolean; onClose: () => void; children: ReactNode;
}) {
  const ref = useRef<HTMLDialogElement>(null);
  const heading = useRef<HTMLHeadingElement>(null);
  useEffect(() => {
    const dialog = ref.current!;
    const trigger = document.activeElement;
    dialog.showModal();
    heading.current?.focus();
    return () => {
      dialog.close();
      if (trigger instanceof HTMLElement && trigger.isConnected) trigger.focus({ preventScroll: true });
    };
  }, []);
  return <dialog ref={ref} className="dialog" aria-labelledby="modal-title" aria-describedby="modal-description"
    onCancel={event => { event.preventDefault(); if (!busy) onClose(); }}>
    <header className="modal-header">
      <div><h2 id="modal-title" ref={heading} tabIndex={-1}>{title}</h2><p id="modal-description">{description}</p></div>
      <button className="icon-button" type="button" aria-label="关闭弹窗" onClick={onClose} disabled={busy}><X size={21} aria-hidden="true" /></button>
    </header>
    {children}
  </dialog>;
}
