#!/usr/bin/env python3
"""Zero-dependency ACME v2 (RFC 8555) client for Let's Encrypt using Python 3 + OpenSSL.

Designed for Alibaba Cloud Linux 4 hosts that have python3 / curl / openssl
without certbot or acme.sh, including non-interactive execution via Aliyun
Command Assistant (two-step DNS-01) and unattended HTTP-01 renewal.

Private keys (account.key and privkey.pem) are generated locally on the server
with mode 0600 and never leave the host.

Examples:
  # 1) Two-step DNS-01 (works before DNS cutover, non-interactive friendly):
  sudo python3 issue-letsencrypt-acme.py \\
    --mode dns-prepare --domains kurocat.cc,www.kurocat.cc --email admin@kurocat.cc
  #    -> Add printed _acme-challenge TXT records in Cloudflare DNS, wait ~60s, then:
  sudo python3 issue-letsencrypt-acme.py --mode dns-complete

  # 2) One-step HTTP-01 (after DNS points to 60.205.218.61, also for cron renewal):
  sudo python3 issue-letsencrypt-acme.py \\
    --mode http-webroot --domains kurocat.cc,www.kurocat.cc --email admin@kurocat.cc \\
    --webroot /var/www/acme-challenge --min-days 30 --reload-cmd "systemctl reload nginx"

  # Add --staging to dry-run against Let's Encrypt Staging without hitting rate limits.
"""

import argparse
import base64
import datetime
import hashlib
import json
import os
import re
import stat
import subprocess
import sys
import tempfile
import time
import urllib.error
import urllib.request
from pathlib import Path

PROD_DIRECTORY = "https://acme-v02.api.letsencrypt.org/directory"
STAGING_DIRECTORY = "https://acme-staging-v02.api.letsencrypt.org/directory"
USER_AGENT = "kurocat-acme-py/1.0"


def b64u(data: bytes) -> str:
    return base64.urlsafe_b64encode(data).rstrip(b"=").decode("ascii")


def run_openssl(args, stdin_bytes=None):
    proc = subprocess.run(
        ["openssl", *args],
        input=stdin_bytes,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        check=False,
    )
    if proc.returncode != 0:
        err = proc.stderr.decode("utf-8", errors="replace").strip()
        raise RuntimeError(f"openssl {' '.join(args)} failed: {err}")
    return proc.stdout


def write_private_file(path: Path, data: bytes, mode: int = 0o600):
    path.parent.mkdir(parents=True, exist_ok=True)
    fd, tmp_name = tempfile.mkstemp(prefix=".tmp-", dir=str(path.parent))
    try:
        os.fchmod(fd, mode)
        with os.fdopen(fd, "wb") as f:
            f.write(data)
        os.replace(tmp_name, path)
    except Exception:
        try:
            os.unlink(tmp_name)
        except OSError:
            pass
        raise


def ensure_rsa_key(path: Path, bits: int):
    if path.exists():
        os.chmod(path, 0o600)
        return
    path.parent.mkdir(parents=True, exist_ok=True)
    pem = run_openssl(["genrsa", str(bits)])
    write_private_file(path, pem, mode=0o600)
    print(f"Generated private key: {path} (RSA-{bits}, mode 0600)")


def extract_rsa_jwk(account_key: Path) -> dict:
    mod_out = run_openssl(["rsa", "-in", str(account_key), "-noout", "-modulus"]).decode("ascii")
    m_mod = re.search(r"Modulus=([0-9A-Fa-f]+)", mod_out)
    if not m_mod:
        raise RuntimeError("Failed to parse RSA modulus from account key")
    n_bytes = bytes.fromhex(m_mod.group(1)).lstrip(b"\x00")

    txt_out = run_openssl(["rsa", "-in", str(account_key), "-noout", "-text"]).decode("ascii", errors="ignore")
    m_exp = re.search(r"publicExponent:\s*(\d+)", txt_out)
    if not m_exp:
        raise RuntimeError("Failed to parse RSA publicExponent from account key")
    e_int = int(m_exp.group(1))
    e_bytes = e_int.to_bytes((e_int.bit_length() + 7) // 8, "big")
    return {"e": b64u(e_bytes), "kty": "RSA", "n": b64u(n_bytes)}


def jwk_thumbprint(jwk: dict) -> str:
    canonical = json.dumps(jwk, separators=(",", ":"), sort_keys=True).encode("ascii")
    return b64u(hashlib.sha256(canonical).digest())


def cert_days_remaining(cert_path: Path, expected_domains):
    if not cert_path.exists():
        return -1
    try:
        out = run_openssl(["x509", "-in", str(cert_path), "-noout", "-enddate", "-ext", "subjectAltName"]).decode("utf-8", errors="ignore")
    except RuntimeError:
        return -1
    sans = set(re.findall(r"DNS:([^,\s]+)", out))
    if not set(expected_domains).issubset(sans):
        return -1
    m = re.search(r"notAfter=(.+)", out)
    if not m:
        return -1
    # OpenSSL format: "Mar 11 10:20:30 2027 GMT"
    dt = datetime.datetime.strptime(m.group(1).strip(), "%b %d %H:%M:%S %Y %Z")
    now = datetime.datetime.now(datetime.timezone.utc).replace(tzinfo=None)
    return int((dt - now).total_seconds() // 86400)


class AcmeClient:
    def __init__(self, directory_url: str, account_key: Path, kid: str = None):
        self.directory_url = directory_url
        self.account_key = account_key
        self.jwk = extract_rsa_jwk(account_key)
        self.thumbprint = jwk_thumbprint(self.jwk)
        self.kid = kid
        self.nonce = None
        self.directory = self._get_json(directory_url)

    def _raw_request(self, url: str, data=None, headers=None, method=None):
        hdrs = {"User-Agent": USER_AGENT}
        if headers:
            hdrs.update(headers)
        req = urllib.request.Request(url, data=data, headers=hdrs, method=method)
        try:
            with urllib.request.urlopen(req, timeout=30) as resp:
                if "Replay-Nonce" in resp.headers:
                    self.nonce = resp.headers["Replay-Nonce"]
                return resp.status, dict(resp.headers.items()), resp.read()
        except urllib.error.HTTPError as exc:
            body = exc.read()
            if exc.headers and "Replay-Nonce" in exc.headers:
                self.nonce = exc.headers["Replay-Nonce"]
            return exc.code, dict(exc.headers.items()) if exc.headers else {}, body

    def _get_json(self, url: str):
        status, _, body = self._raw_request(url, method="GET")
        if status >= 400:
            raise RuntimeError(f"GET {url} failed ({status}): {body.decode('utf-8', errors='replace')}")
        return json.loads(body.decode("utf-8"))

    def _get_nonce(self) -> str:
        if self.nonce:
            n = self.nonce
            self.nonce = None
            return n
        status, _, body = self._raw_request(self.directory["newNonce"], method="HEAD")
        if status not in (200, 204) or not self.nonce:
            raise RuntimeError(f"Failed to fetch Replay-Nonce ({status}): {body!r}")
        n = self.nonce
        self.nonce = None
        return n

    def signed_post(self, url: str, payload, use_jwk: bool = False, accept: str = "application/json"):
        for attempt in range(3):
            nonce = self._get_nonce()
            protected = {"alg": "RS256", "nonce": nonce, "url": url}
            if use_jwk or not self.kid:
                protected["jwk"] = self.jwk
            else:
                protected["kid"] = self.kid
            protected_b64 = b64u(json.dumps(protected, separators=(",", ":")).encode("utf-8"))
            if payload is None:
                payload_b64 = ""
            else:
                payload_b64 = b64u(json.dumps(payload, separators=(",", ":")).encode("utf-8"))
            signing_input = f"{protected_b64}.{payload_b64}".encode("ascii")
            sig = run_openssl(["dgst", "-sha256", "-sign", str(self.account_key)], stdin_bytes=signing_input)
            jws = json.dumps({
                "protected": protected_b64,
                "payload": payload_b64,
                "signature": b64u(sig),
            }).encode("utf-8")
            status, headers, body = self._raw_request(
                url,
                data=jws,
                headers={"Content-Type": "application/jose+json", "Accept": accept},
                method="POST",
            )
            if status == 400 and b"badNonce" in body and attempt < 2:
                continue
            if status >= 400:
                raise RuntimeError(f"ACME POST {url} failed ({status}): {body.decode('utf-8', errors='replace')}")
            return status, headers, body
        raise RuntimeError(f"ACME POST {url} failed after badNonce retries")

    def register_account(self, email: str = None):
        payload = {"termsOfServiceAgreed": True}
        if email:
            payload["contact"] = [f"mailto:{email}"]
        _, headers, _ = self.signed_post(self.directory["newAccount"], payload, use_jwk=True)
        loc = headers.get("Location") or headers.get("location")
        if not loc:
            raise RuntimeError("ACME newAccount response missing Location header")
        self.kid = loc
        return loc

    def create_order(self, domains):
        payload = {"identifiers": [{"type": "dns", "value": d} for d in domains]}
        _, headers, body = self.signed_post(self.directory["newOrder"], payload)
        order = json.loads(body.decode("utf-8"))
        order_url = headers.get("Location") or headers.get("location")
        return order_url, order

    def fetch_json(self, url: str):
        _, _, body = self.signed_post(url, None)
        return json.loads(body.decode("utf-8"))

    def poll_until(self, url: str, target_statuses, timeout_s: int = 120):
        deadline = time.time() + timeout_s
        while time.time() < deadline:
            data = self.fetch_json(url)
            st = data.get("status")
            if st in target_statuses:
                return data
            if st == "invalid":
                raise RuntimeError(f"ACME resource invalid at {url}: {json.dumps(data, ensure_ascii=False)}")
            time.sleep(3)
        raise RuntimeError(f"Timed out waiting for {url} to reach {target_statuses}")

    def finalize_and_install(self, order_url: str, finalize_url: str, domains, privkey: Path, fullchain: Path):
        san_ext = "subjectAltName=" + ",".join(f"DNS:{d}" for d in domains)
        csr_der = run_openssl([
            "req", "-new", "-sha256",
            "-key", str(privkey),
            "-subj", f"/CN={domains[0]}",
            "-addext", san_ext,
            "-outform", "DER",
        ])
        self.signed_post(finalize_url, {"csr": b64u(csr_der)})
        order = self.poll_until(order_url, {"valid"}, timeout_s=120)
        cert_url = order.get("certificate")
        if not cert_url:
            raise RuntimeError(f"Valid order missing certificate URL: {order}")
        _, _, pem_chain = self.signed_post(cert_url, None, accept="application/pem-certificate-chain")
        write_private_file(fullchain, pem_chain, mode=0o644)
        print(f"Installed trusted certificate chain: {fullchain}")
        info = run_openssl(["x509", "-in", str(fullchain), "-noout", "-subject", "-issuer", "-dates", "-ext", "subjectAltName"])
        print(info.decode("utf-8", errors="replace").strip())


def parse_domains(raw: str):
    out = []
    for item in raw.split(","):
        d = item.strip().lower()
        if d and d not in out:
            out.append(d)
    if not out:
        raise SystemExit("Error: --domains must list at least one domain.")
    return out


def cloudflare_txt_host(domain: str, apex: str) -> str:
    fqdn = f"_acme-challenge.{domain}"
    suffix = f".{apex}"
    if fqdn.endswith(suffix):
        return fqdn[:-len(suffix)]
    return fqdn


def main():
    p = argparse.ArgumentParser(description="Zero-dependency Let's Encrypt ACME v2 client (Python 3 + OpenSSL)")
    p.add_argument("--mode", required=True, choices=("dns-prepare", "dns-complete", "http-webroot"))
    p.add_argument("--domains", default="kurocat.cc,www.kurocat.cc", help="Comma-separated domains")
    p.add_argument("--email", default="", help="Contact email for Let's Encrypt expiry alerts (recommended)")
    p.add_argument("--ssl-dir", default="/etc/nginx/ssl/kurocat.cc", help="Directory for privkey.pem / fullchain.pem / account.key")
    p.add_argument("--state-file", default="/var/lib/kurocat-acme/pending-order.json", help="State file for two-step DNS-01")
    p.add_argument("--webroot", default="/var/www/acme-challenge", help="Webroot for --mode http-webroot")
    p.add_argument("--min-days", type=int, default=0, help="Skip issuance if existing fullchain.pem has >= N days left")
    p.add_argument("--reload-cmd", default="", help="Optional shell command to run after installing cert (e.g. 'systemctl reload nginx')")
    p.add_argument("--staging", action="store_true", help="Use Let's Encrypt Staging CA for dry-run testing")
    args = p.parse_args()

    ssl_dir = Path(args.ssl_dir)
    account_key = ssl_dir / "account.key"
    privkey = ssl_dir / "privkey.pem"
    fullchain = ssl_dir / "fullchain.pem"
    state_file = Path(args.state_file)
    directory_url = STAGING_DIRECTORY if args.staging else PROD_DIRECTORY

    if args.mode == "dns-complete":
        if not state_file.exists():
            raise SystemExit(f"Error: state file not found: {state_file} (run --mode dns-prepare first)")
        state = json.loads(state_file.read_text(encoding="utf-8"))
        client = AcmeClient(state["directory"], Path(state["account_key"]), kid=state["account_kid"])
        for ch in state["challenges"]:
            if ch["already_valid"]:
                continue
            print(f"Triggering DNS-01 verification for {ch['domain']} ...")
            client.signed_post(ch["challenge_url"], {})
            client.poll_until(ch["authz_url"], {"valid"}, timeout_s=120)
            print(f"Verified DNS-01 for {ch['domain']}.")
        client.finalize_and_install(
            state["order_url"],
            state["finalize_url"],
            state["domains"],
            Path(state["privkey"]),
            Path(state["fullchain"]),
        )
        state_file.unlink(missing_ok=True)
        if args.reload_cmd:
            subprocess.run(args.reload_cmd, shell=True, check=True)
        return

    domains = parse_domains(args.domains)
    if args.min_days > 0:
        days = cert_days_remaining(fullchain, domains)
        if days >= args.min_days:
            print(f"Certificate {fullchain} still valid for {days} days (>= {args.min_days}); skipping.")
            return

    ensure_rsa_key(account_key, 4096)
    ensure_rsa_key(privkey, 2048)

    client = AcmeClient(directory_url, account_key)
    client.register_account(args.email or None)
    order_url, order = client.create_order(domains)
    finalize_url = order["finalize"]

    if args.mode == "dns-prepare":
        challenges = []
        apex = domains[0]
        for authz_url in order["authorizations"]:
            authz = client.fetch_json(authz_url)
            domain = authz["identifier"]["value"]
            if authz.get("status") == "valid":
                challenges.append({"domain": domain, "authz_url": authz_url, "already_valid": True})
                continue
            dns_ch = next((c for c in authz["challenges"] if c["type"] == "dns-01"), None)
            if not dns_ch:
                raise RuntimeError(f"No dns-01 challenge offered for {domain}")
            key_auth = f"{dns_ch['token']}.{client.thumbprint}"
            txt_value = b64u(hashlib.sha256(key_auth.encode("ascii")).digest())
            challenges.append({
                "domain": domain,
                "authz_url": authz_url,
                "challenge_url": dns_ch["url"],
                "txt_fqdn": f"_acme-challenge.{domain}",
                "cf_name": cloudflare_txt_host(domain, apex),
                "txt_value": txt_value,
                "already_valid": False,
            })

        state = {
            "directory": directory_url,
            "account_key": str(account_key),
            "account_kid": client.kid,
            "privkey": str(privkey),
            "fullchain": str(fullchain),
            "order_url": order_url,
            "finalize_url": finalize_url,
            "domains": domains,
            "challenges": challenges,
        }
        write_private_file(state_file, json.dumps(state, indent=2).encode("utf-8"), mode=0o600)
        print("\n=== Add the following DNS TXT records in Cloudflare (TTL Auto / 1 min) ===")
        for ch in challenges:
            if ch["already_valid"]:
                print(f"- {ch['domain']}: already valid (no TXT needed)")
            else:
                print(f"- Type: TXT | Name: {ch['cf_name']} ({ch['txt_fqdn']}) | Value: {ch['txt_value']}")
        print(f"\nSaved pending order state to {state_file}.")
        print("After TXT records propagate (verify with `dig +short TXT _acme-challenge.kurocat.cc`), run:")
        print(f"  sudo python3 {Path(__file__).name} --mode dns-complete --state-file {state_file}")
        return

    if args.mode == "http-webroot":
        webroot = Path(args.webroot)
        challenge_dir = webroot / ".well-known" / "acme-challenge"
        challenge_dir.mkdir(parents=True, exist_ok=True)
        written_files = []
        try:
            for authz_url in order["authorizations"]:
                authz = client.fetch_json(authz_url)
                domain = authz["identifier"]["value"]
                if authz.get("status") == "valid":
                    continue
                http_ch = next((c for c in authz["challenges"] if c["type"] == "http-01"), None)
                if not http_ch:
                    raise RuntimeError(f"No http-01 challenge offered for {domain}")
                token = http_ch["token"]
                if not re.fullmatch(r"[A-Za-z0-9_-]+", token):
                    raise RuntimeError(f"Unexpected ACME token format: {token!r}")
                key_auth = f"{token}.{client.thumbprint}"
                token_path = challenge_dir / token
                token_path.write_text(key_auth, encoding="ascii")
                os.chmod(token_path, stat.S_IRUSR | stat.S_IWUSR | stat.S_IRGRP | stat.S_IROTH)
                written_files.append(token_path)
                print(f"Triggering HTTP-01 verification for {domain} ...")
                client.signed_post(http_ch["url"], {})
                client.poll_until(authz_url, {"valid"}, timeout_s=120)
                print(f"Verified HTTP-01 for {domain}.")
        finally:
            for f in written_files:
                f.unlink(missing_ok=True)

        client.finalize_and_install(order_url, finalize_url, domains, privkey, fullchain)
        if args.reload_cmd:
            subprocess.run(args.reload_cmd, shell=True, check=True)


if __name__ == "__main__":
    main()
