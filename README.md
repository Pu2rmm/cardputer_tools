# Cardputer Tools

Conjunto de ferramentas **defensivas** de rede para o **M5Stack Cardputer**
(ADV e v1.1), reunidas num menu em carrossel. Feito em C++ com PlatformIO e a
biblioteca M5Cardputer.

> ⚠️ **Uso responsável.** Todas as ferramentas apenas **escutam** o ar ou
> analisam a própria rede: nenhuma envia ataques, derruba dispositivos ou
> interfere em qualquer rede. Use somente na sua própria rede ou com autorização
> do responsável. No Brasil, acessar ou atrapalhar redes e dispositivos de
> terceiros sem autorização é crime (Lei 12.737/2012).

## Ferramentas

### 📡 Radar WiFi
Analisador passivo de redes ao redor. Lista as redes por intensidade de sinal,
com canal e tipo de segurança, aponta redes abertas/WEP e mostra um gráfico de
ocupação dos canais com sugestão do melhor canal (1, 6 ou 11).

### 🛡️ Detector de Deauth
Monitor de ataques de desautenticação (deauth/disassoc). Põe o rádio em modo
monitor, varre os canais e conta os quadros de deauth e disassoc que passam no
ar, com taxa por segundo, gráfico por canal e lista dos alvos (mostrando o nome
da rede quando identificado). Alerta visual e sonoro quando há atividade.

### 👯 Detector de Evil Twin
Procura redes falsas: agrupa os pontos de acesso pelo nome (SSID) e destaca os
nomes que aparecem com mais de um MAC. Marca em **vermelho** quando as
seguranças divergem (forte indício de rede gêmea maliciosa) e em **amarelo**
quando são vários MACs com a mesma segurança (normalmente repetidor/mesh).

### 🎯 Anti-Tracker BLE
Escuta o Bluetooth e identifica rastreadores por perto (AirTag/Find My, Tile,
SmartTag), mostrando tipo, sinal e há quanto tempo cada um aparece. Alerta
quando um tracker persiste por muito tempo — possível sinal de que está
acompanhando você.

### 🏠 Sentinela da Rede
Conecta na sua rede WiFi e mapeia os aparelhos conectados (IP e MAC) via ARP.
Depois da varredura inicial, avisa com alerta e som sempre que um **aparelho
novo** entra na rede.

## Hardware

- M5Stack Cardputer ADV **ou** v1.1 (SoC ESP32-S3)
- Cabo USB-C para gravação

### Módulos opcionais (ferramentas futuras)
- **nRF24L01** — para o analisador de espectro 2,4 GHz
- **CC1101** — para o monitor Sub-GHz (encaixa melhor no ADV, via Cap CC1101)

## Como compilar e gravar

1. Instale o [VS Code](https://code.visualstudio.com/) e a extensão **PlatformIO IDE**.
2. Abra esta pasta no VS Code.
3. Ajuste a porta em `platformio.ini` (`upload_port`), se necessário.
4. Clique em **Build** (✓) e depois em **Upload** (→).

> A primeira compilação baixa a plataforma ESP32 e as bibliotecas
> (M5Cardputer e NimBLE), então pode demorar alguns minutos.

## Controles

**Menu (carrossel)**
| Tecla | Ação |
|------|------|
| `,` / `/` | navegar entre as ferramentas (setas esquerda/direita) |
| `Enter` | abrir a ferramenta |

**Em qualquer ferramenta**
| Tecla | Ação |
|------|------|
| `` ` `` (esc) | voltar ao menu |
| `g` | girar a tela (0 a 3) |

**Radar WiFi:** `;`/`.` navega · `Enter` detalhes · `r` escaneia · `a` auto-scan

**Detector de Deauth:** `Tab` alterna gráfico/lista · `espaço` trava o canal ·
`;`/`.` muda canal (travado) ou navega na lista · `r` zera · `s` som

**Detector de Evil Twin:** `;`/`.` navega · `Enter` detalha os MACs · `r` escaneia

**Anti-Tracker BLE:** `;`/`.` navega · `r` zera · `s` som

**Sentinela da Rede:** escolha a rede (`;`/`.` + `Enter`), digite a senha
(`Enter` conecta, `Del` apaga, `` ` `` cancela) · na vigilância: `;`/`.` navega ·
`r` remapeia · `s` som

## Licença

MIT. Sinta-se livre para usar, modificar e compartilhar.
