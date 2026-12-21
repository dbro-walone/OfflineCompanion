# KuroCat 官网（kurocat.cc）国内源站部署与回滚方案

> **当前生产状态**：北京国内源站（`60.205.218.61`）已承载 `kurocat.cc` 官网与 `/download/download-manifest.json`、`/downloads/<tag>/<file>` 国内高速下载中心，全面替代旧 WorkBuddy 镜像，并与 GitHub Releases 官方 SHA-256 保持同步校验。
> **历史记录（2026-12-12 v2 备包阶段）**：首版静态包（`20261211-9fadf8c`）、Let's Encrypt 正式证书（覆盖 `kurocat.cc` 与 `www.kurocat.cc`，到期 2027-03-11）、原生 `systemd` 自动续期（`kurocat-acme-renew.service` + `timer`）及 Cloudflare DNS-only 切流生效后，v2 升级完成了插件市场入口接入、国内高速下载中心与 [`scripts/sync-domestic-downloads.sh`](../scripts/sync-domestic-downloads.sh) 建设，彼时新静态部署包曾暂存于本地仓外目录（`/tmp/kuro-homepage-v2-dist/`）待发布。

---

## 一、已确认的线上基线（2026-12-11）

- **备案信息**：网站名称「黑猫桌面小站」，域名 `kurocat.cc`，ICP 管局审核通过，备案号 `京ICP备2025127017号-4`（页面页脚已加入并链接至 `https://beian.miit.gov.cn/`）。
- **DNS 与托管状态**：
  - 权威 NS：`achiel.ns.cloudflare.com` / `zariyah.ns.cloudflare.com`（阿里云云解析 DNS 未接入，**不可**使用阿里云旧记录覆盖）。
  - Cloudflare 当前生效记录：
    1. `@`（`kurocat.cc`）：`A 60.205.218.61`（DNS-only / 灰云），阿里公共 DNS 已解析至新地址
    2. `www`（`www.kurocat.cc`）：`A 60.205.218.61`（DNS-only / 灰云）
    3. `workshop`（`workshop.kurocat.cc`）：`CNAME kurocat-workshop.pages.dev`（Proxied）—— 独立仓库 `chanke17/KuroCat-Workshop`，保持不动
    4. `@`（`kurocat.cc`）：Google Search Console 验证 `TXT` —— 完整保留
  - 两条临时 `_acme-challenge` TXT 记录已删除；原 Cloudflare Pages 项目未主动删除，仍可用于快速回滚。
- **北京国内服务器生产状态**：
  - 实例 ID：`ddbc24e95758438b9d8e2f684c054a85`（阿里云北京轻量应用服务器，Alibaba Cloud Linux 4，2 vCPU / 2 GiB，公网 IP `60.205.218.61`，到期 2027-05-26，已装命令助手）。
  - 原有 Nginx 完整备份：`/root/backup-kurocat-nginx-20261211-1834`；原有 `8080` / `8081` 站点及 `default_server` 均保持不动。
  - 首版上线目录：`/srv/kurocat-site/releases/20261211-9fadf8c`，`/srv/kurocat-site/current` 当前指向该目录。
  - 证书与续期：`/srv/kurocat-site/tls/issue-letsencrypt-acme.py` 已在本机签出 Let's Encrypt 正式证书（到期 2027-03-11，私钥未离开服务器），并已安装 `kurocat-acme-renew.service` + `kurocat-acme-renew.timer`。
- **尚未证实的外部状态**：
  - **GSC Sitemap 抓取状态**：官网与工坊 sitemap 在 Google Search Console 均已重新提交成功，但列表仍显示「无法抓取」，目前尚无 Googlebot 新抓取成功的证据，不可宣称该状态已清除。
  - **国内下载源站（`kurocat.cc`）**：当前生产已由北京源站承载 `/download/download-manifest.json` 与 `/downloads/<tag>/<asset>`，全面替代旧 WorkBuddy 镜像，并与 GitHub Releases 官方 SHA-256 保持同步校验。

---

## 二、静态产物生成来源与打包

1. **源码构建（修改 `scripts/homepage/release.json`、模板或中英文文案后执行）**：
   ```bash
   python3 scripts/homepage/build.py
   ```
   - 依据 `scripts/homepage/release.json`（当前已同步至 GitHub `v1.7.3` 正式发布元数据，发布日期 `2026-12-04`，含各平台精确字节数与官方 SHA-256）生成 `homepage/index.html`、`homepage/en/index.html`、`homepage/download/index.html`、`homepage/en/download/index.html`、`homepage/download/download-manifest.json` 与中文字体子集 `homepage/assets/fonts/zcool-kuaile-subset.woff2`。
   - 同步维护的静态事实文档：`homepage/obs-guide/index.html`、`homepage/404.html`、`homepage/sitemap.xml`、`homepage/llms.txt`、`homepage/llms-full.txt`。
   - 官网所有渲染资源（CSS、自托管 WOFF2 字体、桌宠 JS/JSON、皮肤 WebP、Favicon、OG 图）全部自托管在 `homepage/` 内，无第三方 CDN 阻塞依赖；`site.js` 中唯一异步外部请求 `api.github.com`（Star 徽章）已增加 3.5 秒超时中止，避免国内网络长挂起。
2. **生成国内源站部署包（排除 `CNAME`，关闭 macOS `xattr` / AppleDouble 元数据导出）**：
   ```bash
   bash scripts/homepage/pack-domestic.sh 20261212-v2 /tmp/kuro-homepage-v2-dist
   ```
   - 产物：`/tmp/kuro-homepage-v2-dist/kurocat-homepage-domestic-20261212-v2.tar.gz` 与对应 `.sha256` 校验文件（不提交进 Git 仓库）。
   - 脚本在 macOS `bsdtar` 下显式传入 `--no-xattrs --no-mac-metadata --no-acls --no-fflags` 并设置 `COPYFILE_DISABLE=1`（GNU `tar` 传入 `--no-xattrs --no-acls`），避免旧包在 Linux 解压时产生大量 `LIBARCHIVE.xattr.com.apple.provenance` 警告。
   - 包含完整站点目录：`/`、`en/`、`download/`、`en/download/`、`obs-guide/`、`assets/`、`pet/`、`site.css`、`legacy.css`、`site.js`、`404.html`、`robots.txt`、`sitemap.xml`、`llms.txt`、`llms-full.txt`、`favicon.ico` 及 IndexNow 校验文件 `adfc0a118a8071782d6de9e7ec8e4d8b.txt`。

### 二（续）、自建源站安装包隔离存储与一键同步（替代 WorkBuddy）

为彻底脱离第三方 WorkBuddy 跳转，安装包直接托管在北京源站 `/srv/kurocat-site/downloads/<tag>/`，与静态站点原子发版目录 `/srv/kurocat-site/current`（`/srv/kurocat-site/releases/<id>`）**完全隔离**，确保替换官网静态包或回滚站点时绝不会误删已缓存的大体积安装包：

```bash
# 1. 在服务器同步 v1.7.3（或未来 v1.8.0）安装包，严格按 download-manifest.json 逐一核对字节数与 SHA-256 后原子落盘：
sudo bash scripts/sync-domestic-downloads.sh \
  --manifest /srv/kurocat-site/current/download/download-manifest.json \
  --dest /srv/kurocat-site/downloads

# 如服务器直连 GitHub 较慢，可在本地拉取后传至 /tmp/kuro-bin 再走 --source-dir（同样严格校验 SHA-256）：
# sudo bash scripts/sync-domestic-downloads.sh --source-dir /tmp/kuro-bin --dest /srv/kurocat-site/downloads

# 2. 随时仅校验线上已落盘文件完整性（不触发下载）：
sudo bash scripts/sync-domestic-downloads.sh --verify-only \
  --manifest /srv/kurocat-site/current/download/download-manifest.json \
  --dest /srv/kurocat-site/downloads
```

- **后续发新版（如 `v1.8.0`）三步完成**：
  1. 更新 `scripts/homepage/release.json` 中的版本号、日期、各平台精确字节数与官方 SHA-256；
  2. 运行 `python3 scripts/homepage/build.py`（同步更新中英文首页、下载页与 `download-manifest.json`）并打包部署新静态站点；
  3. 在北京源站运行一次 `sync-domestic-downloads.sh` 同步新版本目录 `/srv/kurocat-site/downloads/v1.8.0/`（旧版本目录自动保留，旧链接不 404）。

---

## 三、北京服务器部署步骤（不覆盖现有默认目录）

### 步骤 1：只读盘点与原配置备份（必做）

登录北京服务器（或通过命令助手执行），**先确认现有 Nginx 配置与端口占用，绝不假设 `/usr/share/nginx/html` 或默认配置可被覆盖**：

```bash
# 1. 查看当前 Nginx 完整生效配置、加载目录与监听端口
nginx -v
nginx -T
ss -tlnp | grep -E ':80|:443'
ls -la /etc/nginx/ /etc/nginx/conf.d/

# 2. 完整备份现有 /etc/nginx 配置与状态快照
BACKUP_DIR="/root/backup-kurocat-nginx-$(date +%Y%m%d-%H%M%S)"
mkdir -p "${BACKUP_DIR}"
cp -a /etc/nginx "${BACKUP_DIR}/etc-nginx"
nginx -T > "${BACKUP_DIR}/nginx-T.snapshot.conf" 2>&1 || true
echo "Backup saved at: ${BACKUP_DIR}"
```

确认：
- `/etc/nginx/nginx.conf` 中包含 `include /etc/nginx/conf.d/*.conf;`（如使用的是 `sites-enabled`，按实际目录放置配置）。
- 阿里云轻量防火墙（安全组）已放行 TCP `80` 和 `443` 入方向流量。

### 步骤 2：上传并解压到隔离的版本化目录

使用独立目录 `/srv/kurocat-site/releases/<release-id>` 与符号链接 `/srv/kurocat-site/current`，避免覆盖服务器原有 Web 目录，并支持秒级原子回滚：

```bash
RELEASE_ID="20261212-v2"
sudo mkdir -p "/srv/kurocat-site/releases/${RELEASE_ID}" /srv/kurocat-site/downloads /var/www/acme-challenge/.well-known/acme-challenge
sudo chmod -R a+rX /var/www/acme-challenge

# 将本地 /tmp/kuro-homepage-v2-dist/kurocat-homepage-domestic-20261212-v2.tar.gz 与 .sha256 上传至 /tmp/ 后校验并解压：
cd /tmp
sha256sum -c kurocat-homepage-domestic-20261212-v2.tar.gz.sha256

sudo tar -xzf /tmp/kurocat-homepage-domestic-20261212-v2.tar.gz \
  -C "/srv/kurocat-site/releases/${RELEASE_ID}"
sudo chown -R root:root "/srv/kurocat-site/releases/${RELEASE_ID}"
sudo chmod -R a+rX "/srv/kurocat-site/releases/${RELEASE_ID}"
sudo ln -sfn "/srv/kurocat-site/releases/${RELEASE_ID}" /srv/kurocat-site/current
```

### 步骤 3：阶段 A（HTTP 引导验证，不改动 `default_server`）

安装最小 HTTP 引导配置 [`deploy/nginx/kurocat.cc.http-bootstrap.conf`](../deploy/nginx/kurocat.cc.http-bootstrap.conf)：

```bash
sudo cp kurocat.cc.http-bootstrap.conf /etc/nginx/conf.d/kurocat.cc.conf
sudo nginx -t && sudo systemctl reload nginx

# 本机或远程通过 Host 头预验证（此时线上 DNS 尚未切换，零影响）：
curl -sS -I --resolve kurocat.cc:80:60.205.218.61 http://kurocat.cc/
curl -sS -I --resolve kurocat.cc:80:60.205.218.61 http://kurocat.cc/en/
curl -sS -I --resolve kurocat.cc:80:60.205.218.61 http://kurocat.cc/obs-guide/
curl -sS -I --resolve kurocat.cc:80:60.205.218.61 http://kurocat.cc/sitemap.xml
curl -sS -I --resolve kurocat.cc:80:60.205.218.61 http://kurocat.cc/vendor/three/   # 应返回 404
curl -sS -I --resolve www.kurocat.cc:80:60.205.218.61 http://www.kurocat.cc/      # 应返回 301 -> http://kurocat.cc/
curl -sS --resolve kurocat.cc:80:60.205.218.61 http://kurocat.cc/ | grep "京ICP备2025127017号-4"
```

### 步骤 4：签发受信任 CA 的免费 HTTPS 证书（服务器本地生成私钥，严禁自签名）

> 已知北京服务器仅有 `python3` / `curl` / `openssl`，无 `certbot` / `acme.sh`，且通过阿里云命令助手执行非交互命令。本仓库已提供零第三方依赖的 Python 3 + OpenSSL ACME v2 客户端 [`deploy/tls/issue-letsencrypt-acme.py`](../deploy/tls/issue-letsencrypt-acme.py)，**私钥直接在服务器本地生成（`chmod 600`）且绝不离开服务器**，原生支持**两步非交互 DNS-01**（切流前即可拿到真证书并验通 443）与**一步自动 HTTP-01 续期**。

证书覆盖 **`kurocat.cc` 与 `www.kurocat.cc`**，统一落盘于 `/etc/nginx/ssl/kurocat.cc/fullchain.pem`（`0644`）与 `/etc/nginx/ssl/kurocat.cc/privkey.pem`（`0600`）：

- **方式 A（首选，免费、无需装包、零停机预签）：仓库内置零依赖 ACME 客户端 + 两步 DNS-01**
  1. 上传 `deploy/tls/issue-letsencrypt-acme.py` 到 `/srv/kurocat-site/tls/issue-letsencrypt-acme.py`：
     ```bash
     sudo mkdir -p /srv/kurocat-site/tls /etc/nginx/ssl/kurocat.cc /var/lib/kurocat-acme
     sudo chmod 700 /etc/nginx/ssl/kurocat.cc /var/lib/kurocat-acme
     # 上传 issue-letsencrypt-acme.py 至 /srv/kurocat-site/tls/ 后执行第 1 步（先可加 --staging 演练）：
     sudo python3 /srv/kurocat-site/tls/issue-letsencrypt-acme.py \
       --mode dns-prepare \
       --domains kurocat.cc,www.kurocat.cc \
       --email <管理员邮箱>
     ```
     - 脚本会在本机自动生成 `account.key`（RSA-4096）与 `privkey.pem`（RSA-2048，留在服务器不外传），保存挂起订单至 `/var/lib/kurocat-acme/pending-order.json`，并打印两条 TXT 记录值。
  2. 在 Cloudflare DNS 添加两条临时 `TXT` 记录（TTL 选 Auto / 1 min）：
     - 名称 `_acme-challenge`（对应 `_acme-challenge.kurocat.cc`）= 脚本输出值 1
     - 名称 `_acme-challenge.www`（对应 `_acme-challenge.www.kurocat.cc`）= 脚本输出值 2
  3. 等待约 30–60 秒确认 TXT 已生效（可用 `curl` 或 `dig` 核对），通过命令助手执行第 2 步完成签发并写入 `fullchain.pem`：
     ```bash
     sudo python3 /srv/kurocat-site/tls/issue-letsencrypt-acme.py --mode dns-complete
     ```
  4. 签发完成后，清理 Cloudflare 中的两条临时 `_acme-challenge*` TXT 记录（**切勿**误删 Google 验证 TXT）。
- **方式 B（切 DNS 后的全自动续期：服务器原生 `systemd` service + timer）**：
  - 一旦 `kurocat.cc` 与 `www.kurocat.cc` 指向 `60.205.218.61`（DNS-only）且 Nginx 已放行 `/.well-known/acme-challenge/`（已在两份 Nginx 配置中内置，且不影响 `8080` / `8081` 站点），使用本仓库提供的可复用 `systemd` 模板安装服务器原生定时续期（**不要**改用外部编辑器/Orca 定时任务）：
    - 服务模板：[`deploy/systemd/kurocat-acme-renew.service`](../deploy/systemd/kurocat-acme-renew.service)（`Type=oneshot`、`UMask=0077`、调用 `issue-letsencrypt-acme.py --mode http-webroot --domains kurocat.cc,www.kurocat.cc --webroot /var/www/acme-challenge --min-days 30 --reload-cmd "systemctl reload nginx"`；模板不硬编码真实邮箱，如需配置联系人邮箱可在服务器创建 `chmod 600` 的 `/etc/default/kurocat-acme-renew` 写入 `ACME_EMAIL=<管理员邮箱>`）
    - 定时器模板：[`deploy/systemd/kurocat-acme-renew.timer`](../deploy/systemd/kurocat-acme-renew.timer)（每天 `02:17:00 UTC` 触发并叠加 `RandomizedDelaySec=1h`，`Persistent=true`）
    ```bash
    # 确保 webroot 目录对 Nginx worker 可读（避免服务 UMask=0077 首次新建父目录权限过严）
    sudo mkdir -p /var/www/acme-challenge/.well-known/acme-challenge
    sudo chmod -R a+rX /var/www/acme-challenge

    # 可选：写入到期通知邮箱（勿提交到 Git）
    # printf 'ACME_EMAIL=%s\n' '<管理员邮箱>' | sudo tee /etc/default/kurocat-acme-renew >/dev/null
    # sudo chmod 600 /etc/default/kurocat-acme-renew

    # 安装并启用原生 systemd 续期定时器
    sudo cp deploy/systemd/kurocat-acme-renew.service /etc/systemd/system/
    sudo cp deploy/systemd/kurocat-acme-renew.timer /etc/systemd/system/
    sudo systemctl daemon-reload
    sudo systemctl enable --now kurocat-acme-renew.timer
    sudo systemctl list-timers kurocat-acme-renew.timer
    ```
  - 证书剩余 `>= 30` 天时脚本自动跳过；剩余 `< 30` 天时通过 HTTP-01 自动续期并以 `0644` 原子更新 `fullchain.pem`，随后执行 `systemctl reload nginx`。
- **方式 C（备选：阿里云免费 DV 证书，同样本机保留私钥）**：
  - 若不想走 ACME，可在服务器本机先生成私钥与 CSR（`openssl req -newkey rsa:2048 -nodes -keyout /etc/nginx/ssl/kurocat.cc/privkey.pem -out /tmp/kurocat.csr -subj "/CN=kurocat.cc" -addext "subjectAltName=DNS:kurocat.cc,DNS:www.kurocat.cc"`），将 CSR 提交至阿里云数字证书管理服务签发受信任 CA DV 证书，再下载 `fullchain.pem` 放回服务器（注意 90 天证书需人工定期续期，优先推荐方式 A+B 自动续期）。

### 步骤 5：阶段 B（启用正式 HTTPS Nginx 配置并切前验证）

确认证书文件存在且权限安全后，切换为正式配置 [`deploy/nginx/kurocat.cc.conf`](../deploy/nginx/kurocat.cc.conf)：

> **路由与内容类型设计说明（已与生产修正对齐）**：
> - **为何移除 3 条精确 `location = /*index.html` 的 301 重定向**：Nginx 处理 `/`、`/en/`、`/obs-guide/` 时，`index index.html` 会发起内部跳转至对应 `index.html`，若存在精确 `location = /index.html { return 301 ... }` 会拦截内部跳转形成 301 死循环。现仅保留无尾斜杠目录的 301（`/en` → `/en/`、`/obs-guide` → `/obs-guide/`），直接访问 `index.html` 依赖页面自带 `<link rel="canonical">`，不引入任何 `if` 重写。
> - **`/sitemap.xml` 的 `Content-Type`**：全局 `mime.types` 默认将 `.xml` 映射为 `text/xml; charset=utf-8`（覆盖 `default_type application/xml`），属于标准有效 XML，Googlebot / Baiduspider 均可正常解析，无需为强制 `application/xml` 增加额外的 `types {}` 覆盖复杂度。

```bash
sudo cp kurocat.cc.conf /etc/nginx/conf.d/kurocat.cc.conf
sudo nginx -t && sudo systemctl reload nginx

# 验证 443 端口真实证书与全部路由：
curl -sS -I --resolve kurocat.cc:443:60.205.218.61 https://kurocat.cc/           # 应为 200
curl -sS -I --resolve www.kurocat.cc:443:60.205.218.61 https://www.kurocat.cc/    # 应为 301 -> https://kurocat.cc/
curl -sS -I --resolve kurocat.cc:443:60.205.218.61 https://kurocat.cc/en/         # 应为 200
curl -sS -I --resolve kurocat.cc:443:60.205.218.61 https://kurocat.cc/download/   # 应为 200
curl -sS -I --resolve kurocat.cc:443:60.205.218.61 https://kurocat.cc/en/download/ # 应为 200
curl -sS -I --resolve kurocat.cc:443:60.205.218.61 https://kurocat.cc/download/download-manifest.json # 应为 200，max-age=300
curl -sS -I --resolve kurocat.cc:443:60.205.218.61 https://kurocat.cc/downloads/v1.7.3/KuroCat-Windows-x64.exe # 应为 200 + Content-Disposition: attachment
curl -sS -I --resolve kurocat.cc:443:60.205.218.61 https://kurocat.cc/downloads/  # 应为 404（禁止目录遍历）
curl -sS -I --resolve kurocat.cc:443:60.205.218.61 https://kurocat.cc/obs-guide/  # 应为 200
curl -sS -I --resolve kurocat.cc:443:60.205.218.61 https://kurocat.cc/sitemap.xml # 应为 200，有效 XML（text/xml; charset=utf-8 或 application/xml）
curl -sS -I --resolve kurocat.cc:443:60.205.218.61 https://kurocat.cc/robots.txt
curl -sS -I --resolve kurocat.cc:443:60.205.218.61 https://kurocat.cc/vendor/three/ # 应为 404 + no-store
```

---

## 四、域名仍在 Cloudflare 下的接入方案与成本对比

当前 `kurocat.cc` 权威 NS 仍在 Cloudflare，生产已采用**方案 1**（将 `@` 与 `www` 切为 DNS-only `A 60.205.218.61`，保留 `workshop` 与 Google 验证 `TXT`，未主动删除原 Cloudflare Pages 项目）。三条演进路径对比如下：

| 方案 | 做法 | 额外成本 | 优点 | 风险与注意事项 |
| :--- | :--- | :--- | :--- | :--- |
| **方案 1（推荐起步）：保留 Cloudflare 权威 NS，仅把 `@` 和 `www` 改为 DNS-only（灰云）A 记录指向 `60.205.218.61`** | 先在 Cloudflare Pages 项目中确认/解除 `kurocat.cc` 与 `www.kurocat.cc` 绑定（避免托管 CNAME 冲突），再将两条 CNAME 改为 `A 60.205.218.61`（**关闭橙云代理 / DNS only**）；`workshop` CNAME 和 Google 验证 `TXT` 保持不动。 | **¥0**（Cloudflare Free 免费） | 改动面最小、零 NS 迁移风险、秒级回滚、`workshop.kurocat.cc` 零影响；国内直连北京服务器无 Cloudflare 代理绕路或 TLS 重置；Googlebot 也能直连抓取不受 Cloudflare 代理拦截。 | 必须关闭橙云代理（否则流量仍走 Cloudflare 海外节点）；海外访问直连北京延迟略增（静态 HTML 约 150–250ms，可接受）。 |
| **方案 2：将权威 NS 从 Cloudflare 迁至阿里云云解析 DNS，按境内/境外线路分流** | 先完整导出 Cloudflare 全部 4 条生效记录（含 `workshop` 与 Google `TXT`），清空阿里云里陈旧的 GitHub Pages 记录并写入正确记录，再在域名注册商修改 NS；境内线路 `@`/`www` 指向 `60.205.218.61`，境外线路可指向 `kurocat.pages.dev` 或同样指向 `60.205.218.61`。 | **¥0**（阿里云云解析免费版支持基础境内/境外分线路；仅需更细运营商线路或 SLA 时才需付费版） | 境内直连北京，境外可选走 Cloudflare Pages 边缘节点（延迟更低）。 | NS 切换有全球 TTL 传播窗口；若境内/境外分双源站，**每次发版必须两边同步更新**，否则易出现中海外内容不一致；迁移前严禁沿用阿里云现有旧记录。 |
| **方案 3：在北京源站前叠加国内 CDN（阿里云 CDN / DCDN / ESA）** | 保留 `60.205.218.61` 为源站，接入已备案域名至国内 CDN 加速分发。 | **按流量/资源包计费**（阿里云 CDN 国内流量按量约 ¥0.24/GB 起，或购买流量包；Cloudflare China 仅企业版且昂贵） | 面向高并发或大图/下载分发时可进一步降低全国各省延迟并保护源站带宽。 | 当前官网静态总包压缩后仅约 3.1 MB（单页首屏仅数百 KB），v1.7.3 全部 6 个原生安装包合计仅约 4.9 MB（单包 326 KB–1.8 MB），直接由北京源站 `/downloads/` 分发；轻量服务器自带月流量包，**起步阶段无需额外购买 CDN**，后续按实际下载流量决定。 |

> **关键提醒**：无论采用方案 1 还是方案 2，**切勿修改 `workshop.kurocat.cc -> kurocat-workshop.pages.dev`** 与 **根域 Google Search Console 验证 `TXT`**；在切换为北京源站后，应尽快到 Google Search Console 对 `https://kurocat.cc/sitemap.xml` 重新提交/验证抓取状态，并检查 `www.kurocat.cc` 301 重定向生效情况。

---

## 五、回滚步骤

### 1. DNS 回滚到 Cloudflare Pages（若采用方案 1，分钟级恢复）
- 在 Cloudflare DNS 中将 `@` 与 `www` 改回 `CNAME kurocat.pages.dev`（Proxied），如曾解绑 Cloudflare Pages 自定义域则重新绑定 `kurocat.cc` 与 `www.kurocat.cc`（注意：上线稳定前**不要**启用 Nginx HSTS，避免回滚受阻）。

### 2. 北京服务器静态版本回滚（秒级）
```bash
sudo ln -sfn "/srv/kurocat-site/releases/<previous-release-id>" /srv/kurocat-site/current
```

### 3. 北京服务器 Nginx 配置完整回滚
```bash
# 移除新增的 kurocat.cc 站点配置，或从步骤 1 备份目录恢复整个 /etc/nginx
sudo rm -f /etc/nginx/conf.d/kurocat.cc.conf
# 如修改过其他原有文件，用备份还原：
# sudo cp -a "${BACKUP_DIR}/etc-nginx/." /etc/nginx/
sudo nginx -t && sudo systemctl reload nginx
```
