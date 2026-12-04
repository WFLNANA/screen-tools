import { useEffect, useState } from 'react';
import type { FormEvent, ReactNode } from 'react';
import { ArrowDownToLine, Boxes, PencilLine, ScanText, Search } from 'lucide-react';
import { channelName, noticeText, pluginIconUrl, pluginLaunchLabel, request } from './api';
import type { Account, Channel, Plugin, PluginLaunchMode, PreviewEntry } from './api';
import { Empty, Modal, Notice, Password } from './components';

export type Operation = 'tool-import' | 'plugin-import' | 'listing' | 'tool-publish' | 'plugin-publish' | 'refresh' | 'user-save';
export type RunOperation = (operation: Operation, form: FormData) => Promise<void>;

interface DialogProps { close: () => void; run: RunOperation }

function OperationForm({ title, description, label, pending, close, perform, disabled, children }: {
  title: string; description: string; label: string; pending: string; close: () => void;
  perform: (form: FormData) => Promise<void>; disabled?: boolean; children?: ReactNode;
}) {
  const [busy, setBusy] = useState(false);
  const [error, setError] = useState('');
  async function submit(event: FormEvent<HTMLFormElement>) {
    event.preventDefault();
    if (busy) return;
    const form = new FormData(event.currentTarget);
    setBusy(true);
    setError('');
    try {
      await perform(form);
    } catch (failure) {
      setError(noticeText(failure));
    } finally {
      setBusy(false);
    }
  }
  return <Modal title={title} description={description} busy={busy} onClose={close}>
    <form onSubmit={submit} aria-busy={busy}>
      <div className="modal-body">
        {error && <Notice text={error} error />}
        {children && <fieldset disabled={busy}>{children}</fieldset>}
      </div>
      <footer className="modal-footer"><button className="button secondary" type="button" onClick={close} disabled={busy}>取消</button>
        <button className="button primary" type="submit" disabled={busy || disabled}>{busy ? pending : label}</button></footer>
    </form>
  </Modal>;
}

const idPattern = '[a-z0-9][a-z0-9\\-]*';
const colorPattern = '#[0-9a-fA-F]{6}';
const hexColor = /^#[0-9a-f]{6}$/i;

function contrastingInk(color: string) {
  const linear = (index: number) => {
    const value = Number.parseInt(color.slice(index, index + 2), 16) / 255;
    return value <= 0.04045 ? value / 12.92 : ((value + 0.055) / 1.055) ** 2.4;
  };
  return 0.2126 * linear(1) + 0.7152 * linear(3) + 0.0722 * linear(5) > 0.179 ? '#000000' : '#ffffff';
}

function PluginColorField({ name, title, value, fallback, change }: {
  name: string; title: string; value: string; fallback: string; change: (value: string) => void;
}) {
  return <div className="form-group">
    <label htmlFor={name}>{title}</label>
    <div className="plugin-color-field">
      <input id={name} name={name} value={value} onChange={event => change(event.target.value)}
        pattern={colorPattern} maxLength={7} spellCheck={false} placeholder="默认" aria-describedby="plugin-color-help" />
      <input type="color" value={hexColor.test(value) ? value : fallback} aria-label={`选择${title}`}
        onChange={event => change(event.target.value)} />
    </div>
  </div>;
}

export function PluginDialog({ plugin, close, run }: DialogProps & { plugin?: Plugin }) {
  const [id, setId] = useState(plugin?.id ?? '');
  const [launchMode, setLaunchMode] = useState<PluginLaunchMode>(plugin?.launchMode ?? 'standalone');
  const [usageHint, setUsageHint] = useState(plugin?.usageHint ?? '');
  const screenshotOcr = id === 'screenshot-ocr';
  const mode = screenshotOcr ? 'host-feature' : launchMode;
  const [iconColor, setIconColor] = useState(plugin?.iconColor || '');
  const [background, setBackground] = useState(plugin?.iconBackgroundColor || '');
  const [selectedIcon, setSelectedIcon] = useState('');
  useEffect(() => () => {
    if (selectedIcon) URL.revokeObjectURL(selectedIcon);
  }, [selectedIcon]);
  const icon = selectedIcon || (plugin?.hasIcon ? pluginIconUrl(plugin.id) : '');
  const ink = hexColor.test(iconColor) ? iconColor : undefined;
  const fill = hexColor.test(background) ? background : undefined;
  const Glyph = plugin?.id === 'file-search' ? Search : plugin?.id === 'batch-rename' ? PencilLine :
    plugin?.id === 'screenshot-ocr' ? ScanText : Boxes;

  return <OperationForm title={plugin ? '编辑插件' : '新建插件'} description="保存为目录草稿，发布目录后在所选渠道生效。"
    label="保存草稿" pending="正在保存…" close={close} perform={form => run('listing', form)}>
    {plugin && <input type="hidden" name="edit" value={plugin.id} />}
    <div className="field-grid">
      <label>插件 ID<input name="id" value={id} onChange={event => setId(event.target.value)} required readOnly={!!plugin} maxLength={64}
        pattern={idPattern} spellCheck={false} aria-describedby="plugin-id-help" />
        <small id="plugin-id-help">使用小写字母、数字和连字符，与签名清单一致。</small></label>
      <label>插件名称<input name="name" defaultValue={plugin?.name} maxLength={80} required /></label>
      <label>分类<input name="category" defaultValue={plugin?.category} maxLength={40} /></label>
      <label>排序<input type="number" name="order" defaultValue={plugin?.order ?? 0} required /></label>
    </div>
    {screenshotOcr && <input type="hidden" name="launchMode" value={mode} />}
    <div className="form-group">
      <label htmlFor="plugin-launch-mode">使用方式</label>
      <select id="plugin-launch-mode" name="launchMode" value={mode} disabled={screenshotOcr}
        aria-describedby="plugin-launch-help" onChange={event => setLaunchMode(event.target.value as PluginLaunchMode)}>
        <option value="standalone">{pluginLaunchLabel('standalone')}</option>
        <option value="host-feature">{pluginLaunchLabel('host-feature')}</option>
      </select>
      <small id="plugin-launch-help">{mode === 'host-feature'
        ? '点击插件卡片查看详情，插件在简助手的功能入口内使用。'
        : '安装后，点击插件卡片打开独立窗口。'}</small>
    </div>
    {mode === 'host-feature' && <div className="form-group">
      <label htmlFor="plugin-usage-hint">使用入口</label>
      <input id="plugin-usage-hint" name="usageHint" value={usageHint} onChange={event => setUsageHint(event.target.value)}
        maxLength={160} required={!screenshotOcr} aria-describedby="plugin-usage-help" />
      <small id="plugin-usage-help">{screenshotOcr ? '默认指引为截图后在截图工具栏点击「提取文字」。'
        : '填写安装后要进入的页面、工具栏或按钮。'}</small>
    </div>}
    <label>描述<textarea name="description" defaultValue={plugin?.description} maxLength={500} rows={3} /></label>
    <label>工具图标<input name="icon" type="file" accept="image/png" aria-describedby="plugin-icon-help"
      onChange={event => setSelectedIcon(event.target.files?.[0] ? URL.createObjectURL(event.target.files[0]) : '')} />
      <small id="plugin-icon-help">{plugin?.hasIcon ? '选择新文件可替换当前图标。' : '可选，建议使用透明 PNG。'}
        最大 256 KiB，宽高各不超过 1024 像素。</small></label>
    <div className="field-grid">
      <PluginColorField name="iconColor" title="图标颜色" value={iconColor} fallback="#285cb3" change={setIconColor} />
      <PluginColorField name="iconBackgroundColor" title="图标背景色" value={background} fallback="#edf2f9" change={setBackground} />
    </div>
    <small id="plugin-color-help">输入 #RRGGBB，清空可恢复默认。为 PNG 指定图标颜色时，透明区域仍保持透明。</small>
    <div className="plugin-icon-preview">
      <span className="plugin-icon-sample" aria-hidden="true"
        style={{ backgroundColor: fill, color: ink || (!icon && fill ? contrastingInk(fill) : undefined) }}>
        {icon ? ink ? <span className="plugin-icon-mask" style={{ maskImage: `url("${icon}")` }} /> :
          <img src={icon} alt="" /> : <Glyph size={26} />}
      </span>
      <small>插件中心预览</small>
    </div>
    <label className="checkbox"><input type="checkbox" name="visible" value="true" defaultChecked={plugin?.visible ?? true} />在插件目录展示</label>
  </OperationForm>;
}

export function UploadDialog({ tools, channel, selected, plugins, close, run }: DialogProps & {
  tools: boolean; channel: Channel; selected?: Plugin; plugins: Plugin[];
}) {
  return <OperationForm title={tools ? '上传工具版本' : '更新插件版本'} close={close}
    description={tools ? '选择构建生成的工具发布包，通过签名校验后即可发布。' : '上传同一次构建生成的插件 ZIP 和签名清单。'}
    label="上传并校验" pending="正在上传并校验…" disabled={!tools && plugins.length === 0}
    perform={form => run(tools ? 'tool-import' : 'plugin-import', form)}>
    <div className="context"><ArrowDownToLine size={18} aria-hidden="true" /><strong>{channelName(channel)}</strong><span>通过校验后由管理员发布</span></div>
    {!tools && <>
      {selected ? <>
        <input type="hidden" name="id" value={selected.id} />
        <div className="static-field"><span>插件</span><strong>{selected.name}</strong><small className="mono">{selected.id}</small></div>
      </> : <label>插件<select name="id" defaultValue="" required>
        <option value="" disabled>选择已有目录条目</option>
        {plugins.map(item => <option key={item.id} value={item.id}>{item.name} ({item.id})</option>)}
      </select></label>}
      <label>签名清单<input name="manifest" type="file" accept=".json,application/json" required /></label>
    </>}
    <label>{tools ? '工具发布包 ZIP' : '插件 ZIP'}<input name="bundle" type="file" accept=".zip,application/zip" required /></label>
  </OperationForm>;
}

export function AccountDialog({ account, close, run }: DialogProps & { account?: Account }) {
  return <OperationForm title={account ? '编辑账号' : '新建账号'} description={account ? '修改角色时也需要设置新密码。' : '为新账号设置角色和密码。'}
    label="保存账号" pending="正在保存…" close={close} perform={form => run('user-save', form)}>
    {account && <input type="hidden" name="edit" value={account.name} />}
    <label>账号<input name="id" defaultValue={account?.name} required readOnly={!!account} maxLength={64}
      pattern={idPattern} autoComplete="off" spellCheck={false} /></label>
    <label>角色<select name="role" defaultValue={account?.role || 'maintainer'} aria-describedby="role-help">
      <option value="maintainer">维护者</option><option value="admin">发布管理员</option>
    </select><small id="role-help">维护者可上传产物和编辑草稿。发布管理员还可发布版本和管理账号。</small></label>
    <div className="form-group"><label htmlFor="account-password">新密码</label><Password id="account-password" /><small id="account-password-help">至少 14 个字符。</small></div>
  </OperationForm>;
}

export function ConfirmDialog({ title, description, perform, close }: {
  title: string; description: string; perform: () => Promise<void>; close: () => void;
}) {
  return <OperationForm title={title} description={description} pending="正在处理…" label={title} close={close} perform={perform} />;
}

export function PreviewDialog({ channel, close }: { channel: Channel; close: () => void }) {
  const [items, setItems] = useState<PreviewEntry[]>();
  const [error, setError] = useState('');
  useEffect(() => {
    const controller = new AbortController();
    request<PreviewEntry[]>(`catalog-preview?channel=${channel}`, { signal: controller.signal })
      .then(setItems).catch(failure => { if (!controller.signal.aborted) setError(noticeText(failure)); });
    return () => controller.abort();
  }, [channel]);
  return <Modal title="所选渠道预览" description="预览采用目录草稿和所选渠道已发布的版本。" onClose={close}>
    <div className="modal-body">
      <div className="context"><strong>{channelName(channel)}</strong>{items && <span>{items.length} 个插件</span>}</div>
      {error ? <Notice text={error} error /> : !items ? <p role="status">正在加载目录…</p> :
        items.length === 0 ? <Empty title="暂无可展示的插件" description="在该渠道发布插件版本后，可在这里预览。" /> :
          <ul className="preview-list">{items.map(item => <li key={item.id}>
            <div><strong>{item.name}</strong><small>{pluginLaunchLabel(item.launchMode)}</small>
              {item.description && <small>{item.description}</small>}
              {item.launchMode === 'host-feature' && item.usageHint && <small>{item.usageHint}</small>}</div>
            <span className="version-tag mono">{item.versions.join(' / ')}</span>
          </li>)}</ul>}
    </div>
    <footer className="modal-footer"><button className="button secondary" onClick={close}>完成</button></footer>
  </Modal>;
}
