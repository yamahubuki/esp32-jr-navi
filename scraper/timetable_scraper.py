import requests
from bs4 import BeautifulSoup
import json
import re


def get_timetable(url, include_rail_name=True, simple_format=False):
    """
    Yahoo!路線情報から時刻表データを取得する

    Args:
        url: Yahoo!路線情報の時刻表URL
        include_rail_name: 路線名を含めるかどうか
        simple_format: Trueの場合、行き先・種別を省略して路線名のみ表示（山手線など）

    Returns:
        時刻表データのリスト（各要素は辞書形式: {'time': 'HH:MM', 'text': '表示テキスト', 'sort_key': 時刻ソート用}）
    """
    # HTMLを取得
    headers = {
        'User-Agent': 'Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36'
    }
    response = requests.get(url, headers=headers)
    response.encoding = 'utf-8'

    # BeautifulSoupでパース
    soup = BeautifulSoup(response.text, 'lxml')

    # Next.jsのJSONデータを抽出
    script_tag = soup.find('script', {'id': '__NEXT_DATA__', 'type': 'application/json'})

    if not script_tag:
        raise ValueError("時刻表データが見つかりませんでした")

    # JSONをパース
    data = json.loads(script_tag.string)

    # 時刻表データを取得
    props = data['props']['pageProps']
    timetable_item = props.get('timetableItem', {})

    # 路線名を取得
    rail_name = timetable_item.get('railName', '')

    # マスターデータを取得
    master = timetable_item.get('master', {})

    # 種別マッピングを作成
    kind_map = {item['id']: item['name'] for item in master.get('kind', [])} if master else {}

    # 行き先マッピングを作成
    destination_map = {item['id']: item['name'] for item in master.get('destination', [])} if master else {}

    # 時刻表データを抽出
    timetable = []
    hour_time_table = timetable_item.get('hourTimeTable', [])

    for hour_data in hour_time_table:
        hour = hour_data['hour']
        min_time_table = hour_data.get('minTimeTable', [])

        for train in min_time_table:
            minute = train['minute']
            time_str = f"{hour.zfill(2)}:{minute.zfill(2)}"

            # シンプルフォーマットの場合（山手線など）
            if simple_format:
                # 路線名から「外回り」「内回り」などを除去してシンプルにする
                simple_rail_name = rail_name.replace('外回り', '').replace('内回り', '').strip()
                train_info = f"{time_str} {simple_rail_name}"
            else:
                # 通常フォーマット（行き先・種別を含む）
                kind_id = str(train.get('kindId', ''))
                destination_id = str(train.get('destinationId', ''))

                # 種別名を取得（各駅停車の場合は空文字）
                kind_name = kind_map.get(kind_id, '')
                if kind_name == '各駅停車':
                    kind_name = ''

                # 行き先名を取得
                destination_name = destination_map.get(destination_id, '')

                # フォーマット: HH:MM 種別行き先行き
                if kind_name:
                    base_info = f"{time_str} {kind_name}{destination_name}行き"
                else:
                    base_info = f"{time_str} {destination_name}行き"

                # 路線名を含める場合
                if include_rail_name:
                    train_info = f"{base_info} ({rail_name})"
                else:
                    train_info = base_info

            # ソート用のキーを作成（HH:MM を分単位に変換）
            hour_int = int(hour)
            minute_int = int(minute)
            sort_key = hour_int * 60 + minute_int

            timetable.append({
                'time': time_str,
                'text': train_info,
                'sort_key': sort_key
            })

    return timetable


def main():
    # 時刻表URL
    url1 = "https://transit.yahoo.co.jp/timetable/22559/1061?kind=1"  # 埼京線
    url2 = "https://transit.yahoo.co.jp/timetable/22559/1051?ym=202512&d=14&hh=11"  # 湘南新宿ライン
    url3 = "https://transit.yahoo.co.jp/timetable/22559/7171?kind=1"  # 山手線

    try:
        # 3路線の時刻表データを取得
        print("埼京線のデータを取得中...")
        timetable1 = get_timetable(url1, include_rail_name=True, simple_format=False)

        print("湘南新宿ラインのデータを取得中...")
        timetable2 = get_timetable(url2, include_rail_name=True, simple_format=False)

        print("山手線のデータを取得中...")
        timetable3 = get_timetable(url3, include_rail_name=False, simple_format=True)

        # 3つの時刻表を結合
        all_timetable = timetable1 + timetable2 + timetable3

        # 時刻順にソート
        all_timetable.sort(key=lambda x: x['sort_key'])

        print(f"\n統合完了: 合計 {len(all_timetable)} 本の列車\n")

        # コンソールに出力
        for train in all_timetable:
            print(train['text'])

        # ファイルにも保存
        with open('timetable_output.txt', 'w', encoding='utf-8') as f:
            for train in all_timetable:
                f.write(train['text'] + '\n')
        print("\n時刻表データをtimetable_output.txtに保存しました")

    except Exception as e:
        print(f"エラーが発生しました: {e}")


if __name__ == "__main__":
    main()
