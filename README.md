# 손목 진동 만보기

ESP32-C3 SuperMini로 만든 손목 진동 만보기다. 버튼을 누르면 손목의 움직임을 세고, 열 번째 진동에 부저와 코인 모터가 휴식을 알린다.

<p align="center">
  <img src="docs/photos/ready.png" width="29%" alt="흰색 케이스에 조립한 만보기의 ready 화면">
  <img src="docs/photos/20261208_150433.jpg" width="33.5%" alt="진동 7회, 경과 시간 9초와 연속성 막대">
  <img src="docs/photos/20261208_150437.jpg" width="33.5%" alt="10회에 도달한 뒤의 take a rest 화면">
</p>

**[대표 영상 · 손목 진동 만보기 제작부터 샌딩 기구 실사용까지](https://youtu.be/BKa-m98BDck)**

[![손목 진동 만보기 제작과 샌딩 기구 테스트를 YouTube에서 재생](https://i.ytimg.com/vi/BKa-m98BDck/maxresdefault.jpg)](https://youtu.be/BKa-m98BDck)

[개발 영상](https://youtu.be/weA0313MJAo) · [작동 영상 1](https://youtube.com/shorts/3OdnM67vH0Y?feature=share) · [작동 영상 2](https://youtube.com/shorts/gl5xiI-oDV8?feature=share)

[제작 기록](docs/blog-post.md) · [결선·동작 카드](docs/card.html) (HTML 파일을 내려받아 브라우저에서 실행)

| 상태 | OLED | 동작 |
| --- | --- | --- |
| 대기 | `ready` | 버튼을 누를 때까지 진동 입력을 무시한다. |
| 측정 | `count`, `work uptime`, 막대게이지 | 진동을 빠르게 반복하면 막대가 차고 멈추면 서서히 줄어든다. 막대가 비어도 횟수는 유지되고 시간은 계속 흐른다. |
| 경고 | `take a rest`, `count: 10`, `work uptime` | 10회째에 집계를 마치고 부저와 모터를 켠다. 버튼을 누를 때까지 횟수는 10으로 고정되고 경과 시간은 계속 흐른다. |

## 배선

기준 보드는 **ESP32-C3 SuperMini**(칩 리비전 0.4, 내장 플래시 4MB)다. 아래 숫자는 기판에 인쇄된 GPIO 번호다. OLED에는 스케치에서 **SDA 6, SCL 7**을 지정했다. [SuperMini 핀 배치도](https://github.com/NologoTech/ESP32C3-Supermini/blob/main/README.md)

| 부품 | SuperMini 연결 | 연결 방법 |
| --- | --- | --- |
| OLED (0.96인치 SSD1306, 128×64 I²C) | SDA → **6**, SCL → **7** | 3.3V 호환 모듈의 VCC는 **3V3**, GND는 **GND**에 연결한다. 기본 주소는 `0x3C`다. |
| 진동 센서 | DO 또는 SIG → **3** | 3.3V 호환 센서의 VCC는 3V3에 연결한다. 기본 설정은 감지 순간 LOW가 되는 디지털 센서용이다. |
| 순간 버튼 | **4** ↔ 버튼 ↔ **GND** | 내부 풀업을 사용한다. 4핀 버튼은 눌렀을 때 서로 연결되는 두 접점을 쓴다. |
| 코인 진동 모듈 | IN 또는 SIG → **5** | 3.3V 신호를 받는 모터 드라이버 입력에 연결한다. 기본값은 HIGH에서 켜짐이다. |
| 능동 부저 모듈 | IN 또는 SIG → **10** | 3.3V 신호를 받는 부저 모듈 입력에 연결한다. 기본값은 HIGH에서 켜짐이다. |

ESP32-C3의 GPIO 신호 전압은 **3.3V**다. 각 모듈의 GND는 SuperMini GND와 공통으로 연결하고, 모터와 부저 전원은 각 모듈의 정격에 맞춘다. 기존 센서의 DO가 5V이면 3.3V로 레벨 변환한다. OLED의 SDA/SCL이 5V로 풀업된 모듈은 양방향 I²C 레벨 시프터를 사용한다. [ESP32-C3 전기적 특성](https://documentation.espressif.com/esp32-c3_datasheet_en.pdf)

**전선 두 가닥만 달린 코인 모터**에는 별도 드라이버가 필요하다. 브러시형 DC 코인 모터라면 게이트 3.3V 이하에서 도통 저항이 명시되고 모터의 기동 전류를 감당하는 N채널 MOSFET을 사용할 수 있다. 모터 +는 정격 전원 +, 모터 −는 드레인, 소스는 공통 GND에 연결한다. GPIO5는 100Ω을 거쳐 게이트에 연결하고 게이트와 GND 사이에 10kΩ을 둔다. 역기전력 보호 다이오드는 모터 양단에 병렬로 연결하며 띠가 있는 쪽이 모터 +다. [Arduino 모터 구동 회로](https://docs.arduino.cc/learn/electronics/transistor-motor-control/) · [신호 입력이 있는 코인 모터 모듈 예시](https://wiki.seeedstudio.com/Grove-Vibration_Motor/)

## 업로드

1. Arduino IDE의 보드 관리자에서 **esp32 by Espressif Systems**, 라이브러리 관리자에서 **U8g2**를 설치한다. [Espressif 보드 패키지 설치 안내](https://docs.espressif.com/projects/arduino-esp32/en/latest/installing.html)
2. [WristVibrationPedometer.ino](WristVibrationPedometer/WristVibrationPedometer.ino)를 열고 **도구 → 보드 → esp32 → ESP32C3 Dev Module**, **Flash Size → 4MB (32Mb)**를 선택한다. [SuperMini 제조사 업로드 안내](https://wiki.nologo.tech/en/product/esp32/esp32c3SuperMini/esp32C3SuperMini.html)
3. USB 데이터 케이블로 SuperMini를 연결하고 해당 포트를 선택해 업로드한다. OLED에 `ready`가 뜨면 GPIO4에 연결한 버튼을 눌러 시작한다.

다른 모듈을 쓰면 스케치 상단에서 설정을 바꾼다. 진동 때 DO가 HIGH가 되는 센서는 `SENSOR_EDGE = RISING`, 주소가 다른 OLED는 `OLED_ADDRESS = 0x3D`로 설정한다. LOW에서 켜지는 모터·능동 부저 모듈은 각각 `MOTOR_ON`, `BUZZER_ON`을 `LOW`로 바꾼다. 수동 피에조 부저 모듈은 `PASSIVE_BUZZER = true`로 바꾸면 2kHz로 울린다. [기본값에 해당하는 진동 센서 예시](https://wiki.seeedstudio.com/Grove-Vibration_Sensor_SW-420/)

## USB 시리얼 디버그

SuperMini를 USB로 연결하고 Arduino IDE 시리얼 모니터에서 보드 포트(이 장치에서는 **COM51**)와 **115200 baud**를 선택한다. 모니터를 늦게 열어도 2초마다 `status`가 나온다. 버튼으로 시작·종료하면 `button_start`·`button_stop`, 진동을 세면 `vibration`, 10회째에는 `alarm_on`이 출력된다. OLED 전송이 실패하거나 복구될 때는 `oled_fault`·`oled_recovered`가 나온다.

- `edges`는 부팅 이후 GPIO3에서 감지한 원시 에지 수다. `count`는 이번 측정의 횟수다. 경고 중 모터 진동으로 `edges`가 늘어도 `count`는 10을 유지한다.
- `DO`와 `BTN`은 로그를 찍는 순간의 센서·버튼 핀 레벨이다. 짧은 펄스는 `edges`의 증가로 확인한다.
- `work_s`는 측정 경과 초, `alarm=1`은 부저·모터를 켠 상태다. `oled=FAULT`는 OLED 통신 오류를 뜻한다.

## 기능 테스트

1. 시작 후 10초간 기다렸다가 한 번 흔든다. 횟수가 1이 되고 시간은 약 `00:00:10`이다.
2. 1분 이상 멈춘다. 막대가 비고 횟수는 1로 유지된다. 다시 한 번 흔들면 2가 된다.
3. 약 0.25초 간격으로 흔들어 막대가 차는지 본다. 9회까지는 조용하고 10회째에 경고 문구와 두 출력이 동시에 켜진다.
4. 경고 중 장치를 가만히 두었다가 다시 흔든다. OLED와 시리얼 로그의 횟수는 10으로 고정되고, 경과 시간은 계속 증가한다. 버튼을 누를 때까지 부저와 모터는 켜져 있다.
5. 버튼을 눌러 소리와 진동이 멈추고 `ready`로 돌아오는지 확인한다. 다시 시작하면 횟수와 시간이 0부터 시작한다. 10회에 이르기 전에도 같은 버튼으로 종료할 수 있다.

**경고에서 OLED가 멈출 때**는 GPIO4 버튼을 눌러 두 출력이 꺼지는지 확인한다. 스케치는 GPIO 인터럽트로 버튼 에지를 기록하고 OLED 전송에 시간 제한을 둔다. OLED가 다시 응답하면 현재 화면을 그린다.

수정본에서도 같은 증상이 있으면 전원을 끄고 모터 모듈을 분리한 뒤 부저만으로 10회 경고를 시험한다. 이때 시간과 버튼이 정상이라면 모터 전원·드라이버·공통 GND 배선을 확인한다.

## 진동 감도와 연속성 막대

감도는 센서 기판의 가변저항으로 조절한다. 펌웨어는 첫 DO 감지 펄스를 즉시 세고, 마지막으로 센 펄스에서 **120ms 이상** 지난 뒤 들어오는 다음 펄스를 센다. 중간에 들어온 펄스는 대기 시간을 연장하지 않는다. 예를 들어 0ms, 20ms, 119ms, 120ms에 펄스가 들어오면 0ms와 120ms의 두 번을 센다. 이 최소 간격은 스케치의 `SENSOR_GAP_MS`에서 바꿀 수 있다.

막대는 감지 한 번에 650ms 분량이 차며 가득 찬 상태에서 2.4초 동안 움직임이 없으면 비워진다. 이 값은 `GAUGE_BOOST_MS`와 `GAUGE_FULL_MS`로 조절한다.
