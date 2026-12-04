export type Tab = 'tool' | 'catalog' | 'versions' | 'history' | 'users';
export type Channel = 'stable' | 'preview';
export type Role = 'admin' | 'maintainer';
export type PluginLaunchMode = 'standalone' | 'host-feature';

export function pluginLaunchLabel(mode?: PluginLaunchMode | null) {
  return mode === 'host-feature' ? '功能扩展' : '独立启动';
}

export interface Session {
  user: string | null;
  admin: boolean;
  csrf: string;
}

export interface Artifact {
  id: string;
  version: string;
  size: number;
  detail: string;
  minHost: string | null;
  maxHost: string | null;
  live: boolean;
  canPublish: boolean;
  canRollback: boolean;
}

export interface Plugin {
  id: string;
  name: string;
  description: string;
  category: string;
  launchMode?: PluginLaunchMode | null;
  usageHint?: string | null;
  order: number;
  visible: boolean;
  hasIcon: boolean;
  iconColor?: string | null;
  iconBackgroundColor?: string | null;
  latestVersion: string | null;
}

export interface AuditEntry {
  time: string;
  user: string;
  action: string;
  target: string;
  result: string;
}

export interface Account { name: string; role: Role }
export interface PreviewEntry {
  id: string;
  name: string;
  description: string;
  launchMode?: PluginLaunchMode | null;
  usageHint?: string | null;
  versions: string[];
}

export interface WorkspaceData {
  artifacts?: Artifact[];
  currentTool?: string | null;
  plugins?: Plugin[];
  operations?: AuditEntry[];
  accounts?: Account[];
}

const page = new URL(location.href);
const rootPath = page.pathname.replace(/\/(?:workspace|index|login)\/?$/i, '/');
const root = new URL(rootPath.endsWith('/') ? rootPath : `${rootPath}/`, page.origin);

export function pluginIconUrl(id: string) {
  return new URL(`api/plugins/${encodeURIComponent(id)}/icon`, root).href;
}

export function workspaceUrl(params = new URLSearchParams()) {
  const url = new URL('workspace', root);
  url.search = params.toString();
  return url.pathname + url.search;
}

export function loginUrl(returnTo?: string) {
  const url = new URL('Login', root);
  if (returnTo) url.searchParams.set('ReturnUrl', returnTo);
  return url.pathname + url.search;
}

export function afterLogin() {
  try {
    const target = new URL(page.searchParams.get('ReturnUrl') || workspaceUrl(), root);
    const acceptedPaths = ['', 'workspace', 'index'].map(path => root.pathname.toLowerCase() + path);
    if (target.origin === root.origin && acceptedPaths.includes(target.pathname.toLowerCase()))
      return target.pathname + target.search;
  } catch {
    // An invalid bookmark falls back to the workspace.
  }
  return workspaceUrl();
}

export class ApiError extends Error {
  constructor(public status: number, message: string) {
    super(message);
  }
}

export async function request<T>(path: string, options?: RequestInit): Promise<T> {
  let response;
  try {
    response = await fetch(new URL(`api/${path}`, root), options);
  } catch (error) {
    if (options?.signal?.aborted) throw error;
    throw new Error('无法连接到发布后台，请稍后重试。');
  }
  if (response.status === 204) return undefined as T;
  const json = response.headers.get('Content-Type')?.includes('json');
  const body = json ? await response.json() : null;
  if (response.ok && json) return body as T;
  const messages: Record<number, string> = {
    401: '登录已失效，请重新登录。',
    403: '当前账号没有访问权限。',
    413: '文件超过服务器允许的上传大小。',
    429: '登录尝试次数过多，请稍后重试。',
  };
  throw new ApiError(response.status, body?.message || messages[response.status] || '后台暂时无法处理请求，请重试。');
}

export function submit<T>(path: string, csrf: string, form = new FormData()) {
  return request<T>(path, { method: 'POST', headers: { 'X-DeskTools-CSRF': csrf }, body: form });
}

export function noticeText(error: unknown) {
  return error instanceof Error ? error.message : '操作失败，请重试。';
}

export function channelName(channel: Channel) {
  return channel === 'preview' ? '预览渠道' : '稳定渠道';
}
