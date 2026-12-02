"use strict";

const main = document.querySelector(".workspace-main");
let request;
let pendingChannel;

function setupDialog(dialog, trigger) {
    if (typeof dialog?.showModal !== "function") return;
    dialog.removeAttribute("open");
    dialog.querySelectorAll("[data-password-toggle]").forEach(button => { button.hidden = false; });
    dialog.showModal();
    (dialog.querySelector("[data-focus-on-load='true']") ?? dialog.querySelector("h2"))?.focus();

    function dismiss() {
        if (dialog.querySelector("form[aria-busy='true']")) return;
        dialog.close();
        if (!trigger) history.replaceState(null, "", dialog.dataset.closeUrl);
        dialog.remove();
        (trigger ?? document.getElementById(dialog.dataset.returnId))?.focus();
    }

    dialog.addEventListener("click", (event) => {
        if (!event.target.closest("[data-close-dialog]") || event.ctrlKey || event.metaKey || event.shiftKey || event.altKey) return;
        event.preventDefault();
        dismiss();
    });
    dialog.addEventListener("cancel", (event) => {
        event.preventDefault();
        dismiss();
    });
}

function prepareDialog(dialog, trigger) {
    const form = dialog.querySelector("form");
    if (form) form.action = trigger.href;
    const entry = trigger.dataset;
    if (!entry.entryId) return;

    if (entry.modal === "upload") {
        const choice = form.elements.id;
        choice.value = entry.entryId;
        const plugin = choice.selectedOptions[0];
        const context = dialog.querySelector("[data-upload-context]");
        const selectedId = document.createElement("input");
        selectedId.type = "hidden";
        selectedId.name = "id";
        selectedId.value = plugin.value;
        dialog.querySelector("[data-upload-choice]").replaceWith(selectedId);
        context.hidden = false;
        context.querySelector("[data-upload-name]").textContent = plugin.textContent;
        context.querySelector("[data-upload-version]").textContent = "当前发布版本 " + plugin.dataset.version;
        return;
    }

    form.elements.id.value = entry.entryId;
    form.elements.id.readOnly = true;
    const title = dialog.querySelector("h2");
    if (entry.modal === "plugin") {
        title.textContent = "编辑插件";
        form.elements.name.value = entry.entryName;
        form.elements.category.value = entry.entryCategory;
        form.elements.order.value = entry.entryOrder;
        form.elements.description.value = entry.entryDescription;
        form.elements.visible.checked = entry.entryVisible === "true";
        if (entry.entryIcon === "true") {
            dialog.querySelector("#plugin-icon-help").textContent = "已上传图标。可选择新文件替换，最多 256 KiB。";
        }
    } else {
        title.textContent = "编辑账号";
        form.elements.role.value = entry.entryRole;
        dialog.querySelector("#management-dialog-description").textContent = "保存时需设置一个新密码。";
    }
}

function initializeWorkspace() {
    const dialog = main?.querySelector("[data-management-dialog]");
    if (dialog) setupDialog(dialog);
    else document.querySelector("[data-focus-on-load='true']")?.focus();
}

function clearRequest() {
    request?.abort();
    request = undefined;
    pendingChannel = undefined;
    main?.removeAttribute("aria-busy");
}

async function loadWorkspace(url, { trigger, push = false } = {}) {
    clearRequest();
    const current = new AbortController();
    request = current;
    if (!trigger) pendingChannel = new URL(url).searchParams.get("channel");
    main.setAttribute("aria-busy", "true");
    try {
        const response = await fetch(url, { signal: current.signal });
        if (request !== current) return;
        if (!response.ok || response.redirected) throw new Error("Workspace load failed");
        const html = await response.text();
        if (request !== current) return;
        const next = new DOMParser().parseFromString(html, "text/html");

        if (trigger) {
            const dialog = next.querySelector("[data-management-dialog]");
            if (!dialog) throw new Error("Dialog unavailable");
            main.append(dialog);
            setupDialog(dialog, trigger);
            return;
        }

        const content = next.querySelector(".workspace-main");
        const sidebar = next.querySelector(".sidebar");
        const breadcrumb = next.querySelector(".breadcrumb");
        if (!content || !sidebar || !breadcrumb) throw new Error("Workspace unavailable");
        document.querySelector(".sidebar").replaceWith(sidebar);
        document.querySelector(".breadcrumb").replaceWith(breadcrumb);
        main.replaceChildren(...content.childNodes);
        document.title = next.title;
        if (push) history.pushState(null, "", url);
        window.scrollTo(0, 0);
        main.focus({ preventScroll: true });
        initializeWorkspace();
    } catch (error) {
        if (error.name !== "AbortError" && request === current) location.assign(url);
    } finally {
        if (request === current) clearRequest();
    }
}

if (main) {
    const workspacePath = new URL(document.querySelector(".brand").href).pathname;
    function isWorkspace(url) {
        return url.origin === location.origin && url.pathname === workspacePath && !url.hash;
    }

    document.addEventListener("click", (event) => {
        if (event.defaultPrevented || event.button !== 0 || event.ctrlKey || event.metaKey || event.shiftKey || event.altKey) return;
        const link = event.target.closest("a[href]");
        if (!link || link.target || link.hasAttribute("download")) return;
        const url = new URL(link.href);
        if (!isWorkspace(url) || link.closest("dialog")) return;
        if (pendingChannel && link.closest(".sidebar, .breadcrumb")) {
            url.searchParams.set("channel", pendingChannel);
        }
        if (link.dataset.modal && typeof window.HTMLDialogElement?.prototype.showModal === "function") {
            event.preventDefault();
            const template = main.querySelector(`template[data-dialog-template="${link.dataset.modal}"]`);
            if (!template) {
                loadWorkspace(url, { trigger: link });
                return;
            }

            clearRequest();
            const dialog = template.content.firstElementChild.cloneNode(true);
            prepareDialog(dialog, link);
            main.append(dialog);
            setupDialog(dialog, link);
            return;
        }
        event.preventDefault();
        if (url.href !== location.href) loadWorkspace(url, { push: true });
        else clearRequest();
    });

    document.addEventListener("submit", (event) => {
        const form = event.target;
        if (event.defaultPrevented || form.method !== "get" || form.target || !main.contains(form)) return;
        const url = new URL(form.action);
        if (!isWorkspace(url)) return;
        url.search = new URLSearchParams(new FormData(form, event.submitter)).toString();
        event.preventDefault();
        loadWorkspace(url, { push: url.href !== location.href });
    });

    window.addEventListener("popstate", () => {
        if (isWorkspace(new URL(location.href))) loadWorkspace(location.href);
        else location.reload();
    });
}

initializeWorkspace();
document.querySelectorAll(".guest-main [data-password-toggle]").forEach(button => { button.hidden = false; });

document.addEventListener("click", (event) => {
    const toggle = event.target.closest("[data-password-toggle]");
    if (!toggle) return;
    const password = document.getElementById(toggle.dataset.passwordToggle);
    if (!password) return;
    const show = password.type === "password";
    password.type = show ? "text" : "password";
    toggle.textContent = show ? "隐藏" : "显示";
    toggle.setAttribute("aria-label", show ? "隐藏密码" : "显示密码");
});

const confirmDialog = document.getElementById("confirm-action");
let pendingAction;
let approvedButton;

document.addEventListener("submit", (event) => {
    const form = event.target;
    const button = event.submitter;
    const message = button?.dataset.confirm;

    if (message && button !== approvedButton) {
        event.preventDefault();
        if (typeof confirmDialog?.showModal !== "function") {
            if (window.confirm(message)) submitConfirmed(form, button);
            return;
        }
        if (confirmDialog.open) return;

        pendingAction = { form, button };
        confirmDialog.returnValue = "cancel";
        document.getElementById("confirm-message").textContent = message;
        document.getElementById("confirm-submit").textContent = button.dataset.confirmLabel;
        confirmDialog.showModal();
        return;
    }

    if (!form.dataset.busyText) return;
    if (form.getAttribute("aria-busy") === "true") {
        event.preventDefault();
        return;
    }
    const label = form.querySelector("[data-button-label]");
    if (label) {
        label.dataset.readyLabel = label.textContent;
        label.textContent = form.dataset.busyText;
    }
    form.setAttribute("aria-busy", "true");
});

function submitConfirmed(form, button) {
    approvedButton = button;
    try {
        form.requestSubmit(button);
    } finally {
        approvedButton = undefined;
    }
}

confirmDialog?.addEventListener("close", () => {
    if (!pendingAction) return;
    const { form, button } = pendingAction;
    pendingAction = undefined;
    if (confirmDialog.returnValue === "continue") {
        submitConfirmed(form, button);
    } else {
        button.focus();
    }
});

window.addEventListener("pageshow", (event) => {
    if (!event.persisted) return;
    for (const form of document.querySelectorAll("form[aria-busy='true']")) {
        form.removeAttribute("aria-busy");
        const label = form.querySelector("[data-ready-label]");
        if (label) label.textContent = label.dataset.readyLabel;
    }
});
