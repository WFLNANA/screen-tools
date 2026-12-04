import type { FormEvent, ReactNode } from 'react';
import { Boxes, ChevronRight, Filter, Search, UserRound } from 'lucide-react';
import type { Account, Artifact, AuditEntry, Channel, Plugin, Tab } from './api';
import { pluginLaunchLabel } from './api';
import { Cell, Empty, RouteLink, Status, Table } from './components';
import type { Navigate } from './components';

export type ReleaseAction = 'publish' | 'withdraw' | 'rollback';
export const actionName: Record<ReleaseAction, string> = { publish: '发布', withdraw: '撤回', rollback: '回退' };

export interface RouteProps {
  channel: Channel;
  params: URLSearchParams;
  navigate: Navigate;
}

export function sectionParams(tab: Tab, channel: Channel, fields: Record<string, string> = {}) {
  return new URLSearchParams({ tab, channel, ...fields });
}

export function withParams(params: URLSearchParams, fields: Record<string, string>) {
  const next = new URLSearchParams(params);
  for (const [name, value] of Object.entries(fields)) {
    if (value) next.set(name, value);
    else next.delete(name);
  }
  return next;
}

function Panel({ title, count, actions, children }: {
  title: string; count: string; actions?: ReactNode; children: ReactNode;
}) {
  return <section className="panel" aria-labelledby="table-title">
    <header className="panel-header"><div><h2 id="table-title">{title}</h2><span className="count">{count}</span></div>{actions}</header>
    {children}
  </section>;
}

function formatSize(bytes: number) {
  const unit = bytes >= 1048576 ? 1048576 : bytes >= 1024 ? 1024 : 1;
  return `${(bytes / unit).toLocaleString('zh-CN', { maximumFractionDigits: 2 })} ${unit === 1048576 ? 'MiB' : unit === 1024 ? 'KiB' : 'B'}`;
}

export function Versions({ tools, artifacts, plugins, admin, channel, params, navigate, confirm }: RouteProps & {
  tools: boolean; artifacts: Artifact[]; plugins: Plugin[]; admin: boolean;
  confirm: (item: Artifact, action: ReleaseAction, label: string) => void;
}) {
  const pluginMap = new Map(plugins.map(plugin => [plugin.id, plugin]));
  const filter = params.get('plugin') || '';
  function filterVersions(event: FormEvent<HTMLFormElement>) {
    event.preventDefault();
    navigate(withParams(params, { plugin: String(new FormData(event.currentTarget).get('plugin') || '') }));
  }
  return <Panel title="已验证版本" count={`${artifacts.length} 项`} actions={!tools &&
    <form className="filter-inline" key={filter} onSubmit={filterVersions}>
      <select name="plugin" aria-label="按插件筛选" defaultValue={filter}>
        <option value="">全部插件</option>
        {plugins.map(item => <option key={item.id} value={item.id}>{item.name}</option>)}
        {filter && !pluginMap.has(filter) && <option value={filter}>{filter}</option>}
      </select>
      <button className="button secondary" type="submit"><Filter size={16} aria-hidden="true" />筛选</button>
    </form>}>
    {artifacts.length === 0 ? <Empty title="暂无已验证版本" description="上传产物并通过签名校验后，即可在列表中发布。" /> :
      <Table headers={[...(!tools ? ['插件'] : []), '版本', '产物', '渠道状态', ...(admin ? ['操作'] : [])]}>
        {artifacts.map(item => {
          const plugin = pluginMap.get(item.id);
          const label = tools ? item.version : `${plugin?.name || item.id} ${item.version}`;
          return <tr key={`${item.id}/${item.version}`} role="row">
            {!tools && <Cell label="插件"><strong>{plugin?.name || item.id}</strong>{plugin && <small className="mono">{item.id}</small>}</Cell>}
            <Cell label="版本"><span className="version-tag mono">{item.version}</span></Cell>
            <Cell label="产物">
              <span>{formatSize(item.size)}</span>
              {item.minHost && <small>主程序 {item.minHost}{item.maxHost ? ` – ${item.maxHost}` : ' 及以上'}</small>}
              {item.detail && (tools ? <details className="release-notes"><summary>发行说明</summary><p>{item.detail}</p></details> : <small>{item.detail}</small>)}
            </Cell>
            <Cell label="渠道状态"><Status tone={item.live ? 'success' : 'neutral'}>{item.live ? '已发布' : '待发布'}</Status></Cell>
            {admin && <Cell label="操作"><div className="row-actions">
              {!tools && !plugin ? <RouteLink className="text-link" params={sectionParams('catalog', channel, { dialog: 'plugin' })} navigate={navigate}>创建目录条目</RouteLink> :
                <>
                  {item.canPublish && <button className="button secondary compact" onClick={() => confirm(item, 'publish', label)} aria-label={`发布 ${label}`}>发布</button>}
                  {item.live && <button className="button ghost danger compact" onClick={() => confirm(item, 'withdraw', label)} aria-label={`撤回 ${label}`}>撤回</button>}
                  {item.canRollback && <button className="button ghost compact" onClick={() => confirm(item, 'rollback', label)} aria-label={`回退 ${label}`}>回退</button>}
                  {!item.canPublish && !item.live && !item.canRollback && <small>—</small>}
                </>}
            </div></Cell>}
          </tr>;
        })}
      </Table>}
  </Panel>;
}

export function Catalog({ plugins, channel, params, navigate }: RouteProps & { plugins: Plugin[] }) {
  const query = (params.get('q') || '').trim().slice(0, 80);
  const term = query.toLowerCase();
  const items = plugins.filter(item => item.name.toLowerCase().includes(term) || item.id.toLowerCase().includes(term));
  function search(event: FormEvent<HTMLFormElement>) {
    event.preventDefault();
    navigate(withParams(params, { q: String(new FormData(event.currentTarget).get('q') || '').trim() }));
  }
  return <Panel title="目录条目" count={`${items.length} 项`} actions={
    <form className="filter-inline" key={query} onSubmit={search}>
      <label className="search-field"><Search size={17} aria-hidden="true" /><input name="q" aria-label="插件名称或 ID"
        placeholder="搜索插件名称或 ID" defaultValue={query} maxLength={80} /></label>
      <button className="button secondary" type="submit">搜索</button>
      {query && <RouteLink className="button ghost" params={withParams(params, { q: '' })} navigate={navigate}>清除</RouteLink>}
    </form>}>
    {items.length === 0 ? <Empty title={plugins.length ? '找不到匹配的插件' : '暂无插件条目'}
      description={plugins.length ? '更换关键词或清除搜索。' : '新建插件后，可从对应条目上传版本。'} /> :
      <Table headers={['插件', '使用方式 / 分类', '目录草稿', '渠道发布版本', '操作']}>
        {items.map(item => <tr key={item.id} role="row">
          <Cell label="插件"><div className="entity"><span className="entity-icon"><Boxes size={19} aria-hidden="true" /></span>
            <div><strong>{item.name}</strong><small className="mono">{item.id}</small></div></div></Cell>
          <Cell label="使用方式 / 分类"><div>{pluginLaunchLabel(item.launchMode)}</div>
            {item.category && <small>{item.category}</small>}</Cell>
          <Cell label="目录草稿"><Status tone={item.visible ? 'accent' : 'neutral'}>{item.visible ? '展示' : '隐藏'}</Status></Cell>
          <Cell label="渠道发布版本">{item.latestVersion ? <RouteLink className="text-link mono" aria-label={`查看 ${item.name} 的版本`}
            params={sectionParams('versions', channel, { plugin: item.id })} navigate={navigate}>{item.latestVersion}<ChevronRight size={15} aria-hidden="true" /></RouteLink> : <small>暂无</small>}</Cell>
          <Cell label="操作"><div className="row-actions">
            <RouteLink className="button ghost compact" params={withParams(params, { dialog: 'plugin', edit: item.id })} navigate={navigate} aria-label={`编辑 ${item.name}`}>编辑</RouteLink>
            <RouteLink className="button secondary compact" params={withParams(params, { dialog: 'upload', plugin: item.id })} navigate={navigate} aria-label={`更新 ${item.name} 的版本`}>更新版本</RouteLink>
          </div></Cell>
        </tr>)}
      </Table>}
  </Panel>;
}

const auditDate = new Intl.DateTimeFormat('sv-SE', { timeZone: 'Asia/Shanghai', dateStyle: 'short', timeStyle: 'medium' });

export function History({ entries, channel, params, navigate }: RouteProps & { entries: AuditEntry[] }) {
  function filter(event: FormEvent<HTMLFormElement>) {
    event.preventDefault();
    const fields = new FormData(event.currentTarget);
    navigate(withParams(sectionParams('history', channel), Object.fromEntries([...fields].map(([key, value]) => [key, String(value).trim()]))));
  }
  return <Panel title="操作记录" count={`${entries.length} 条`}>
    <form className="history-filter" key={params.toString()} onSubmit={filter}>
      <label>开始日期<input type="date" name="from" defaultValue={params.get('from') || ''} /></label>
      <label>结束日期<input type="date" name="through" defaultValue={params.get('through') || ''} /></label>
      <label>操作者<input name="author" maxLength={64} defaultValue={params.get('author') || ''} /></label>
      <label>渠道<select name="publishedChannel" defaultValue={params.get('publishedChannel') || ''}>
        <option value="">全部渠道</option><option value="stable">稳定渠道</option><option value="preview">预览渠道</option>
      </select></label>
      <label>结果<select name="outcome" defaultValue={params.get('outcome') || ''}>
        <option value="">全部结果</option><option value="ok">成功</option><option value="error">失败</option>
      </select></label>
      <div className="row-actions"><button className="button primary" type="submit"><Filter size={16} aria-hidden="true" />筛选</button>
        <RouteLink className="button ghost" params={sectionParams('history', channel)} navigate={navigate}>清除</RouteLink></div>
    </form>
    {entries.length === 0 ? <Empty title="没有符合条件的记录" description="调整筛选条件后重试。" /> :
      <Table headers={['时间（北京时间）', '操作者', '操作', '目标', '结果']}>
        {entries.map((item, index) => <tr key={`${item.time}/${index}`} role="row">
          <Cell label="时间"><time className="mono" dateTime={item.time}>{auditDate.format(new Date(item.time))}</time></Cell>
          <Cell label="操作者">{item.user}</Cell><Cell label="操作">{item.action}</Cell>
          <Cell label="目标"><span className="mono">{item.target}</span></Cell>
          <Cell label="结果"><Status tone={item.result === '成功' ? 'success' : 'danger'}>{item.result === '成功' ? '成功' : '失败'}</Status>
            {item.result !== '成功' && <small>{item.result.replace(/^失败 · /, '')}</small>}</Cell>
        </tr>)}
      </Table>}
  </Panel>;
}

export function Accounts({ accounts, user, params, navigate }: RouteProps & { accounts: Account[]; user: string }) {
  return <Panel title="当前账号" count={`${accounts.length} 个`}>
    <Table headers={['账号', '角色', '操作']}>
      {accounts.map(account => <tr key={account.name} role="row">
        <Cell label="账号"><div className="entity"><span className="entity-icon"><UserRound size={19} aria-hidden="true" /></span>
          <div><strong className="mono">{account.name}</strong>{account.name === user && <small>当前登录</small>}</div></div></Cell>
        <Cell label="角色"><Status tone={account.role === 'admin' ? 'accent' : 'neutral'}>{account.role === 'admin' ? '发布管理员' : '维护者'}</Status></Cell>
        <Cell label="操作"><RouteLink className="button secondary compact" params={withParams(params, { dialog: 'account', edit: account.name })}
          navigate={navigate} aria-label={`编辑 ${account.name}`}>编辑</RouteLink></Cell>
      </tr>)}
    </Table>
  </Panel>;
}
