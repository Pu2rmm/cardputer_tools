<div align="center">

# 🛡️ Cardputer Tools

**Canivete suíço de rede — defensivo — para o M5Stack Cardputer**

Um conjunto de ferramentas de segurança de rede que apenas **escutam, detectam e auditam**,
reunidas num menu em carrossel com visual estilo HUD. Feito em C++ / PlatformIO.

![plataforma](https://img.shields.io/badge/plataforma-M5Stack%20Cardputer-blue)
![esp32](https://img.shields.io/badge/chip-ESP32--S3-informational)
![licença](https://img.shields.io/badge/licença-MIT-green)

<br>

<img src="docs/menu.jpg" width="440" alt="Menu Cardputer Tools rodando na tela externa do ADV">

</div>

---

> ⚠️ **Uso responsável.** Todas as ferramentas apenas **escutam** o ar, analisam a **sua
> própria** rede ou conversam entre aparelhos do próprio dono. Nenhuma envia ataques, derruba
> dispositivos ou interfere em rede nenhuma. Use somente na sua própria rede ou com autorização
> do responsável. No Brasil, acessar ou atrapalhar redes e dispositivos de terceiros sem
> autorização é crime (Lei 12.737/2012) — e radioamadores respondem também perante a Anatel.

---

## ✨ Destaques

- **Foco defensivo / blue-team** — detecta ataques e mapeia a própria rede, sem nunca atacar.
- **10 ferramentas** num menu carrossel com **molduras octógono neon** e fundo HUD.
- **Atualização OTA pela WiFi** (pelo navegador) — sem cabo e sem botão.
- **Chat direto entre dois Cardputers** via ESP-NOW, sem internet.
- **Descanso de tela** com relógio de ponteiros + abertura animada.
- Roda no **Cardputer v1.1** e no **Cardputer ADV** (com a tela externa 320×240 do kit).

## 🧰 Ferramentas

| # | Ferramenta | O que faz |
|---|------------|-----------|
| 📡 | **Radar WiFi** | Lista as redes ao redor com sinal, canal e aponta o melhor canal. |
| 🛡️ | **Detector de Deauth** | Em modo promíscuo, avisa quando há ataques de desautenticação por perto. |
| 👥 | **Detector Evil Twin** | Identifica pontos de acesso falsos (redes "gêmeas" tentando se passar pela real). |
| 🔵 | **Anti-Tracker BLE** | Varre o Bluetooth atrás de rastreadores (AirTag, Tile, SmartTag) próximos. |
| 🏠 | **Sentinela da Rede** | Monitora quem está na sua rede (via ARP) e alerta quando aparece aparelho novo. |
| 💬 | **Chat ESP-NOW** | Conversa direta entre dois Cardputers, sem WiFi nem internet. |
| 🔍 | **Scanner de Rede** | Descobre os aparelhos da rede, escaneia portas, identifica serviço, fabricante (OUI) e tipo do dispositivo. |
| 🌐 | **DNS Resolver** | Resolve domínio → IP e o reverso (IP → nome, via PTR). |
| 🖥️ | **Terminal** | Três abas numa só: **Shell** de comandos, **Serial (UART)** pelo Grove, e cliente **Telnet** pela WiFi. |
| ⬇️ | **Atualizar (OTA)** | Grava uma firmware nova pela WiFi, pelo navegador. |

## 🖥️ Hardware

- **M5Stack Cardputer** (StampS3 / ESP32-S3, teclado de 56 teclas, tela 240×135).
- Opcional: **kit de tela externa do Cardputer ADV** (ST7789 320×240) — o sistema roda espelhado
  nas duas telas no alvo `cardputer_adv`.

## 🚀 Compilar e gravar

Projeto em **PlatformIO** (VS Code). Dois alvos:

| Alvo | Aparelho |
|------|----------|
| `cardputer` | Cardputer v1.1 (só a tela nativa) |
| `cardputer_adv` | Cardputer ADV (com a tela externa do kit) |

Bibliotecas (o PlatformIO baixa sozinho): `M5Cardputer`, `NimBLE-Arduino`.
Partição: `default_8MB.csv` (com espaço de OTA).

```bash
# compilar e gravar pelo cabo (primeira vez)
pio run -e cardputer -t upload          # v1.1
pio run -e cardputer_adv -t upload      # ADV
```

## 📶 Atualização OTA (sem cabo)

Depois da primeira gravação pelo cabo, as próximas vão pela WiFi:

1. Compile (**Build**) o firmware no PlatformIO.
2. No Cardputer, abra **Atualizar (OTA)** → ele conecta no WiFi e mostra `http://<IP>` e o modelo.
3. No navegador (PC ou celular, mesma rede), abra o endereço, envie o **`firmware.bin`** da pasta
   certa (`.pio/build/cardputer/` para o v1.1, `.pio/build/cardputer_adv/` para o ADV) e clique em
   **Atualizar**. O aparelho grava e reinicia sozinho.

> A rede do Scanner/Sentinela/DNS/OTA é a salva no **Sentinela da Rede** — configure-a lá uma vez.

## ⌨️ Controles

| Tecla | Ação |
|-------|------|
| `,` `/` (ou `;` `.`) | Girar o carrossel do menu (esquerda / direita) |
| `ENTER` | Abrir a ferramenta / confirmar |
| `` ` `` (crase) | Voltar ao menu |
| `g` | Girar a tela (0–3) |

## 📷 Capturas

| DNS Resolver | Atualização OTA |
|:---:|:---:|
| ![DNS Resolver](docs/dns.jpg) | ![OTA](docs/ota.jpg) |
| **Anti-Tracker BLE** | **Detector de Deauth** |
| ![Anti-Tracker BLE](docs/tracker.jpg) | ![Detector de Deauth](docs/deauth.jpg) |
| **Terminal — Telnet** | **Terminal — Serial** |
| ![Terminal Telnet](docs/terminal_telnet.jpg) | ![Terminal Serial](docs/terminal_serial.jpg) |

## 📝 Licença

MIT — veja o arquivo [LICENSE](LICENSE).

## 👤 Autor

Feito por **Rodrigo (PU2RMM)** — radioamador, Pariquera-Açu/SP 🇧🇷
