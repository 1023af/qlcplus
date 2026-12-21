# Audio Lab — site sozinho (sem QLC+)

RTA 20 Hz–20 kHz e detetor de feedback com o **micro do telemóvel na plateia**,
e o mesmo ecrã (alarme, conselho de EQ, histórico, perfis por micro/sala) em
todos os aparelhos que abrirem o link, por exemplo o PC da sala de som.
É a mesma página do `/audiolab` do QLC+ Ultimate, com um servidor Node próprio.

O browser só dá o microfone em **https**, por isso o telemóvel tem de abrir o
site por https (Cloudflare Tunnel ou Tailscale Funnel, ver em baixo).

## Instalar no LXC com Docker

```sh
cd /opt
git clone --depth 1 --filter=blob:none --sparse -b ultimate https://github.com/1023af/qlcplus audiolab-src
cd audiolab-src && git sparse-checkout set tools/audiolab-site && cd tools/audiolab-site
cp .env.example .env
sed -i "s/^AUDIOLAB_KEY=.*/AUDIOLAB_KEY=$(openssl rand -hex 16)/" .env
docker compose up -d --build
grep AUDIOLAB_KEY .env        # esta é a chave do link
```

Fica em `http://<ip-do-lxc>:8088/?k=<chave>` (só rede de casa, sem micro no telemóvel).

Atualizar: `cd /opt/audiolab-src && git pull && cd tools/audiolab-site && docker compose up -d --build`.
Os perfis e o histórico ficam no volume `audiolab-data` (não se perdem ao atualizar).

## https com endereço fixo e grátis

**A) Cloudflare Tunnel (o que já tens no LXC):** Zero Trust → Networks → Tunnels →
o teu túnel → Public hostname → `audio.<teu-domínio>` → `http://localhost:8088`.
O endereço só muda se o domínio mudar.

**B) Tailscale Funnel (sem domínio):** endereço fixo `https://audiolab.<tailnet>.ts.net`,
aberto à internet, o telemóvel não precisa de Tailscale.
1. Consola Tailscale → DNS: MagicDNS e HTTPS Certificates ligados.
2. Access controls: dar `funnel` aos nós (`"nodeAttrs": [{"target": ["autogroup:member"], "attr": ["funnel"]}]`).
3. Settings → Keys → gerar auth key → `TS_AUTHKEY=` no `.env`.
4. `docker compose --profile funnel up -d`

## Usar

- Telemóvel na plateia: `https://…/?k=<chave>` → perfil → ▶ CAPTAR (ecrã sempre ligado).
- PC da sala de som: o mesmo link → vê tudo ao mesmo tempo.
- Sem a chave o site responde 401. Não partilhes o link fora da equipa.

Testes: `npm install && npm test`. Página: `npm run sync` copia a do QLC+.
