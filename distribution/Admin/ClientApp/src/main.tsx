import { useEffect, useState } from 'react';
import type { FormEvent } from 'react';
import { createRoot } from 'react-dom/client';
import { ArrowRight, Boxes, ChevronRight, Clock3, Eye, GitBranch, LogOut, Menu, Package, Plus, Shield, Upload, Users, X } from 'lucide-react';
import { afterLogin, ApiError, channelName, loginUrl, noticeText, request, submit, workspaceUrl } from './api';
import type { Artifact, Channel, Session, Tab, WorkspaceData } from './api';
import { Brand, Modal, Notice, Password, RouteLink } from './components';
import type { Navigate } from './components';
import { AccountDialog, ConfirmDialog, PluginDialog, PreviewDialog, UploadDialog } from './dialogs';
import type { RunOperation } from './dialogs';
import { Accounts, actionName, Catalog, History, sectionParams, Versions, withParams } from './pages';
import type { ReleaseAction } from './pages';
import './styles.css';

const sections = {
  tool: { title: '工具版本', description: '管理 Windows 安装包和差异更新产物。', icon: Package },
  catalog: { title: '插件目录', description: '管理插件中心的条目、排序和展示状态。', icon: Boxes },
  versions: { title: '插件版本', description: '上传签名产物，发布、撤回或回退插件版本。', icon: GitBranch },
  history: { title: '发布记录', description: '查看操作人、发布目标和执行结果。', icon: Clock3 },
  users: { title: '账号管理', description: '管理发布管理员和维护者。', icon: Users },
};
const tabs = Object.keys(sections) as Tab[];

function Login({ session }: { session: Session }) {
  const [error, setError] = useState('');
  const [busy, setBusy] = useState(false);
  useEffect(() => { if (session.user) location.replace(afterLogin()); }, [session.user]);
  async function signIn(event: FormEvent<HTMLFormElement>) {
    event.preventDefault();
    if (busy) return;
    setBusy(true);
    setError('');
    try {
      await submit('login', session.csrf, new FormData(event.currentTarget));
      location.replace(afterLogin());
    } catch (failure) {
      setError(noticeText(failure));
      setBusy(false);
    }
  }
  return <main className="login-view">
    <div className="login-art" aria-hidden="true"><div className="art-grid" /><span className="art-icon"><Boxes size={96} strokeWidth={1} /></span></div>
    <section className="login-card" aria-labelledby="login-heading">
      <Brand />
      <h1 id="login-heading">登录发布后台</h1>
      <p className="login-description">使用发布管理员或维护者账号登录。</p>
      {error && <Notice text={error} error />}
      <form className="login-form" onSubmit={signIn} aria-busy={busy}>
        <label htmlFor="username">账号<input id="username" name="user" autoComplete="username" spellCheck={false} maxLength={64} required /></label>
        <div className="form-group"><label htmlFor="login-password">密码</label><Password id="login-password" current /></div>
        <button className="button primary" type="submit" disabled={busy || !!session.user}>{busy ? '正在登录…' : '登录'}<ArrowRight size={18} aria-hidden="true" /></button>
      </form>
    </section>
  </main>;
}

function App() {
  const [session, setSession] = useState<Session>();
  const [error, setError] = useState('');
  const [attempt, setAttempt] = useState(0);
  const isLogin = /\/login\/?$/i.test(location.pathname);
  useEffect(() => {
    const controller = new AbortController();
    request<Session>('session', { signal: controller.signal }).then(value => {
      if (controller.signal.aborted) return;
      if (!isLogin && !value.user) location.replace(loginUrl(location.pathname + location.search));
      else setSession(value);
    }).catch(failure => { if (!controller.signal.aborted) setError(noticeText(failure)); });
    return () => controller.abort();
  }, [attempt, isLogin]);
  if (!session) return <main className="loading-screen">
    {error ? <><Notice text={error} error /><button className="button secondary" onClick={() => { setError(''); setAttempt(attempt + 1); }}>重试</button></> :
      <p role="status">正在加载发布后台…</p>}
  </main>;
  return isLogin ? <Login session={session} /> : <Workspace session={session} />;
}

type Confirmation = { item: Artifact; action: ReleaseAction; label: string } | 'refresh';

function Workspace({ session }: { session: Session }) {
  const [search, setSearch] = useState(location.search);
  const [refresh, setRefresh] = useState(0);
  const [result, setResult] = useState<{ key: string; data?: WorkspaceData; error?: string }>();
  const [notice, setNotice] = useState<{ text: string; error?: boolean }>();
  const [confirmation, setConfirmation] = useState<Confirmation>();
  const [menuOpen, setMenuOpen] = useState(false);
  const [signingOut, setSigningOut] = useState(false);

  const params = new URLSearchParams(search);
  const candidate = params.get('tab') as Tab;
  const tab = tabs.includes(candidate) ? candidate : 'tool';
  const channel: Channel = params.get('channel') === 'preview' ? 'preview' : 'stable';
  const edit = (params.get('edit') || '').slice(0, 64);
  const dialog = params.get('dialog') || (tab === 'catalog' && edit ? 'plugin' : '');
  const pluginId = (params.get('plugin') || '').slice(0, 64);
  const filter = sectionParams(tab, channel);
  if (tab === 'versions' && pluginId) filter.set('plugin', pluginId);
  if (tab === 'history') for (const key of ['from', 'through', 'author', 'publishedChannel', 'outcome']) {
    const value = params.get(key);
    if (value) filter.set(key, value);
  }
  const query = filter.toString();
  const data = result?.key === query ? result.data : undefined;
  const error = result?.key === query ? result.error : undefined;
  const plugins = data?.plugins || [];
  const selected = plugins.find(item => item.id === pluginId);
  const section = sections[tab];
  const scoped = tab === 'tool' || tab === 'catalog' || tab === 'versions';

  useEffect(() => {
    function onBack() {
      setSearch(location.search);
      setConfirmation(undefined);
      setMenuOpen(false);
    }
    window.addEventListener('popstate', onBack);
    return () => window.removeEventListener('popstate', onBack);
  }, []);

  useEffect(() => { document.title = `${sections[tab].title} · 简助手发布后台`; }, [tab]);

  useEffect(() => {
    const controller = new AbortController();
    request<WorkspaceData>(`workspace?${query}`, { signal: controller.signal })
      .then(value => { if (!controller.signal.aborted) setResult({ key: query, data: value }); })
      .catch(failure => {
        if (controller.signal.aborted) return;
        if (failure instanceof ApiError && failure.status === 401) location.replace(loginUrl(location.pathname + location.search));
        else setResult({ key: query, error: noticeText(failure) });
      });
    return () => controller.abort();
  }, [query, refresh]);

  const navigate: Navigate = (next, replace = false) => {
    const url = workspaceUrl(next);
    if (`${location.pathname}${location.search}` === url) return;
    if (replace) history.replaceState(null, '', url);
    else history.pushState({ openedDialog: next.has('dialog') && !dialog }, '', url);
    setSearch(location.search);
    setMenuOpen(false);
    if (next.get('tab') !== tab || next.get('channel') !== channel) setNotice(undefined);
  };

  function closeDialog() {
    if (history.state?.openedDialog) history.back();
    else navigate(withParams(params, { dialog: '', edit: '', ...(tab === 'catalog' ? { plugin: '' } : {}) }), true);
  }

  const run: RunOperation = async (operation, form) => {
    const startedAt = location.search;
    try {
      const result = await submit<{ message: string }>(`operations/${operation}?channel=${channel}`, session.csrf, form);
      if (operation === 'user-save' && form.get('id') === session.user) {
        const nextTab = form.get('role') === 'admin' ? 'users' : 'tool';
        location.replace(loginUrl(workspaceUrl(sectionParams(nextTab, channel))));
        return;
      }
      if (location.search === startedAt) {
        if (operation === 'plugin-import') navigate(sectionParams('versions', channel, { plugin: String(form.get('id')) }), true);
        else if (dialog) closeDialog();
        setConfirmation(undefined);
      }
      setNotice({ text: result.message });
      setRefresh(value => value + 1);
    } catch (failure) {
      if (failure instanceof ApiError && failure.status === 401) location.replace(loginUrl(location.pathname + location.search));
      throw failure;
    }
  };

  async function signOut() {
    setSigningOut(true);
    try {
      await submit('logout', session.csrf);
      location.replace(loginUrl());
    } catch (failure) {
      if (failure instanceof ApiError && failure.status === 401) location.replace(loginUrl());
      else setNotice({ text: noticeText(failure), error: true });
      setSigningOut(false);
    }
  }

  const route = { channel, params, navigate };
  const modalParams = (kind: string) => withParams(params, { tab, channel, dialog: kind, edit: '' });
  const plugin = edit ? plugins.find(item => item.id === edit) : undefined;
  const account = edit ? data?.accounts?.find(item => item.name === edit) : undefined;
  const missing = edit && ((tab === 'catalog' && dialog === 'plugin' && !plugin) || (tab === 'users' && dialog === 'account' && !account));

  return <div className="layout">
    <a className="skip-link" href="#content">跳到主要内容</a>
    <aside className="sidebar">
      <div className="sidebar-head"><Brand /><button className="icon-button mobile-menu" aria-label={menuOpen ? '关闭导航' : '打开导航'}
        aria-expanded={menuOpen} aria-controls="main-nav" onClick={() => setMenuOpen(!menuOpen)}>
        {menuOpen ? <X size={23} aria-hidden="true" /> : <Menu size={23} aria-hidden="true" />}</button></div>
      <nav className={menuOpen ? 'menu menu-open' : 'menu'} id="main-nav" aria-label="后台导航">
        {tabs.filter(item => item !== 'users' || session.admin).map(item => {
          const { title, icon: Icon } = sections[item];
          return <RouteLink className="nav-link" key={item} params={sectionParams(item, channel)} navigate={navigate} aria-current={item === tab ? 'page' : undefined}>
            <Icon size={19} aria-hidden="true" />{title}<ChevronRight className="nav-arrow" size={16} aria-hidden="true" />
          </RouteLink>;
        })}
      </nav>
      <div className="sidebar-footer">
        <span className="avatar"><Shield size={18} aria-hidden="true" /></span>
        <div className="identity"><strong title={session.user || ''}>{session.user}</strong><small>{session.admin ? '发布管理员' : '维护者'}</small></div>
        <button className="icon-button" aria-label="退出登录" title="退出登录" disabled={signingOut} onClick={signOut}><LogOut size={18} aria-hidden="true" /></button>
      </div>
    </aside>

    <div className="workspace">
      <div className="topbar"><span>发布后台</span><ChevronRight size={15} aria-hidden="true" /><strong>{section.title}</strong></div>
      <main id="content" className="content" tabIndex={-1}>
        <header className="page-header">
          <div><h1>{section.title}</h1><p>{section.description}</p></div>
          <div className="header-actions">
            {tab === 'tool' && <RouteLink className="button primary" params={modalParams('upload')} navigate={navigate}><Upload size={18} aria-hidden="true" />上传工具版本</RouteLink>}
            {tab === 'catalog' && <>
              <RouteLink className="button secondary" params={modalParams('preview')} navigate={navigate}><Eye size={18} aria-hidden="true" />预览目录</RouteLink>
              {session.admin && <button className="button secondary" disabled={!data} onClick={() => setConfirmation('refresh')}>发布目录</button>}
              <RouteLink className="button primary" params={modalParams('plugin')} navigate={navigate}><Plus size={18} aria-hidden="true" />新建插件</RouteLink>
            </>}
            {tab === 'versions' && data && (plugins.length ?
              <RouteLink className="button primary" params={modalParams('upload')} navigate={navigate}><Upload size={18} aria-hidden="true" />更新版本</RouteLink> :
              <RouteLink className="button primary" params={sectionParams('catalog', channel, { dialog: 'plugin' })} navigate={navigate}><Plus size={18} aria-hidden="true" />新建插件</RouteLink>)}
            {tab === 'users' && session.admin && <RouteLink className="button primary" params={modalParams('account')} navigate={navigate}><Plus size={18} aria-hidden="true" />新建账号</RouteLink>}
          </div>
        </header>

        {scoped && <section className="scope" aria-label="发布范围">
          <div className="scope-control"><span className="scope-icon"><GitBranch size={20} aria-hidden="true" /></span><div><strong>发布渠道</strong>
            <nav className="segmented" aria-label="发布渠道">
              {(['stable', 'preview'] as const).map(value => <RouteLink key={value} navigate={navigate}
                params={withParams(params, { tab, channel: value, dialog: '', edit: '' })} aria-current={channel === value ? 'page' : undefined}>{channelName(value)}</RouteLink>)}
            </nav></div></div>
          {tab === 'tool' && <div className="scope-summary"><span>当前发布版本</span><strong className="mono">{data ? data.currentTool || '暂无发布' : '—'}</strong></div>}
          {tab === 'versions' && selected && <div className="scope-summary"><span>{selected.name} · 当前发布版本</span><strong className="mono">{selected.latestVersion || '暂无发布'}</strong></div>}
        </section>}
        {notice && <Notice text={notice.text} error={notice.error} />}
        {error ? <div className="error-panel"><Notice text={error} error /><button className="button secondary" onClick={() => {
          setResult(undefined);
          setRefresh(value => value + 1);
        }}>重试</button></div> : !data ? <div className="loading panel" role="status">正在加载{section.title}…</div> : <>
          {(tab === 'tool' || tab === 'versions') && <Versions {...route} tools={tab === 'tool'} artifacts={data.artifacts || []} plugins={plugins}
            admin={session.admin} confirm={(item, action, label) => setConfirmation({ item, action, label })} />}
          {tab === 'catalog' && <Catalog {...route} plugins={plugins} />}
          {tab === 'history' && <History {...route} entries={data.operations || []} />}
          {tab === 'users' && <Accounts {...route} accounts={data.accounts || []} user={session.user!} />}
        </>}
      </main>
    </div>

    {data && missing ? <Modal title="找不到条目" description="该链接对应的插件或账号已不存在。" onClose={closeDialog}>
      <footer className="modal-footer"><button className="button secondary" onClick={closeDialog}>返回列表</button></footer>
    </Modal> : data && <>
      {tab === 'catalog' && dialog === 'plugin' && <PluginDialog key={plugin?.id ?? ''} plugin={plugin} close={closeDialog} run={run} />}
      {tab === 'catalog' && dialog === 'preview' && <PreviewDialog channel={channel} close={closeDialog} />}
      {scoped && dialog === 'upload' && <UploadDialog key={`${tab}/${pluginId}`} tools={tab === 'tool'} channel={channel}
        selected={selected} plugins={plugins} close={closeDialog} run={run} />}
      {tab === 'users' && dialog === 'account' && session.admin && <AccountDialog key={edit} account={account} close={closeDialog} run={run} />}
    </>}
    {confirmation && <ConfirmDialog close={() => setConfirmation(undefined)}
      title={confirmation === 'refresh' ? '发布目录' : `确认${actionName[confirmation.action]}`}
      description={confirmation === 'refresh' ? `将当前目录草稿发布到${channelName(channel)}？` :
        `${actionName[confirmation.action]} ${confirmation.label}？此操作将更改${channelName(channel)}。`}
      perform={async () => {
        const form = new FormData();
        if (confirmation === 'refresh') await run('refresh', form);
        else {
          form.set('id', confirmation.item.id);
          form.set('version', confirmation.item.version);
          form.set('action', confirmation.action);
          await run(tab === 'tool' ? 'tool-publish' : 'plugin-publish', form);
        }
      }} />}
  </div>;
}

createRoot(document.getElementById('root')!).render(<App />);
